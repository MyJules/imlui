// What the core asks of the OS that a backend may know better: the clipboard, the app's own folder, the user's languages
// and date formats, the light or dark mode. The window backend answers with SDL's functions (it covers every platform);
// what no backend answers is asked of the OS here, on a desktop, so a program without SDL still has it.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // GetUserPreferredUILanguages, GetLocaleInfoEx, RegGetValueW
#include <objbase.h> // CoTaskMemFree
#include <shlobj.h>  // SHGetKnownFolderPath
#endif

export module imlui.platform.os_services;

import std;

export namespace imlui::platform {

/// How the user writes dates and times; unset: the OS doesn't say.
struct DatePreferences {
    std::optional<int> firstWeekday; ///< 0: Sunday
    /// The order of a numeric date.
    enum class Order { YearMonthDay, DayMonthYear, MonthDayYear };
    std::optional<Order> order;
    std::optional<bool> hour24;
};

/// A backend's functions; null: it has none, and the desktop's own answer is used (the clipboard: one in memory).
struct OsServices {
    std::string (*clipboardText)() = nullptr;
    bool (*setClipboardText)(const std::string& text) = nullptr;
    bool (*hasClipboardText)() = nullptr;
    /// imlui.platform.clipboard's text fields are about to use it (a browser listens for the page's pastes).
    void (*useClipboard)() = nullptr;
    std::optional<bool> (*darkMode)() = nullptr;
    std::vector<std::string> (*languages)() = nullptr;
    DatePreferences (*dates)() = nullptr; ///< the order and the clock; firstWeekday is imlui.platform.date_preferences'
    std::optional<std::filesystem::path> (*prefPath)(const std::string& org, const std::string& app,
                                                     std::string* error) = nullptr;
    /// The character the key `imguiKey` (an ImGuiKey) types on the user's keyboard layout, with Shift held or not; ""
    /// when it types none or the backend doesn't know (imlui.input.key_label uses the US layout's then).
    std::string (*keyCharacter)(int imguiKey, bool shift) = nullptr;
    /// Keeps the screen from dimming, sleeping and its saver (true), or lets the system do as it is set again.
    void (*keepScreenOn)(bool on) = nullptr;
};

/// Uses `services` from now on: a backend's when its window is created, {} when it is destroyed. Main thread only.
void setOsServices(const OsServices& services);
[[nodiscard]] const OsServices& osServices();

/// The answers, from the backend or the desktop itself. languages: tags, best first ("uk-UA"). prefPath: the folder for
/// `app`'s files, created when missing.
[[nodiscard]] std::optional<bool> osDarkMode();
[[nodiscard]] std::vector<std::string> osLanguages();
[[nodiscard]] DatePreferences osDates();
[[nodiscard]] std::optional<std::filesystem::path> osPrefPath(const std::string& org, const std::string& app,
                                                              std::string* error);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

OsServices& services() {
    static OsServices s;
    return s;
}

std::filesystem::path fromUtf8(std::string_view text) { return {std::u8string{text.begin(), text.end()}}; }

#if defined(_WIN32)
std::optional<int> localeNumber(LCTYPE what) {
    DWORD value = 0;
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, what | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&value),
                        sizeof value / sizeof(wchar_t)) == 0)
        return std::nullopt;
    return static_cast<int>(value);
}
#else
std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}
#endif

/// The folder the OS keeps the user's app data in.
std::optional<std::filesystem::path> userDataFolder() {
#if defined(_WIN32)
    PWSTR path = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path);
    std::optional<std::filesystem::path> folder;
    if (SUCCEEDED(result)) folder = path;
    CoTaskMemFree(path);
    return folder;
#else
    const std::string home = environment("HOME");
#if defined(__APPLE__)
    if (!home.empty()) return fromUtf8(home) / "Library" / "Application Support";
#else
    if (const std::string data = environment("XDG_DATA_HOME"); !data.empty()) return fromUtf8(data);
    if (!home.empty()) return fromUtf8(home) / ".local" / "share";
#endif
    return std::nullopt;
#endif
}

} // namespace

void setOsServices(const OsServices& s) { services() = s; }
const OsServices& osServices() { return services(); }

std::optional<bool> osDarkMode() {
    if (const auto fn = services().darkMode) return fn();
#if defined(_WIN32)
    DWORD light = 1;
    DWORD size = sizeof light;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS)
        return light == 0;
#endif
    return std::nullopt;
}

std::vector<std::string> osLanguages() {
    if (const auto fn = services().languages) return fn();
    std::vector<std::string> tags;
#if defined(_WIN32)
    ULONG count = 0;
    ULONG length = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length) || length == 0) return tags;
    std::wstring names(length, L'\0');
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &length)) return tags;
    for (const auto name : std::views::split(names, L'\0')) {
        std::string tag; // a language tag is ASCII
        for (const wchar_t c : name)
            tag += static_cast<char>(c);
        if (!tag.empty()) tags.push_back(std::move(tag));
    }
#else
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        std::string tag = environment(variable); // uk_UA.UTF-8
        tag.resize(std::min(tag.size(), tag.find_first_of(".@")));
        std::ranges::replace(tag, '_', '-');
        if (tag.empty() || tag == "C" || tag == "POSIX") continue;
        tags.push_back(std::move(tag));
        break;
    }
#endif
    return tags;
}

DatePreferences osDates() {
    if (const auto fn = services().dates) return fn();
    DatePreferences p;
#if defined(_WIN32)
    if (const std::optional<int> order = localeNumber(LOCALE_IDATE))
        p.order = *order == 2   ? DatePreferences::Order::YearMonthDay
                  : *order == 1 ? DatePreferences::Order::DayMonthYear
                                : DatePreferences::Order::MonthDayYear;
    if (const std::optional<int> clock = localeNumber(LOCALE_ITIME)) p.hour24 = *clock == 1;
#endif
    return p;
}

std::optional<std::filesystem::path> osPrefPath(const std::string& org, const std::string& app, std::string* error) {
    if (const auto fn = services().prefPath) return fn(org, app, error);
    std::optional<std::filesystem::path> folder = userDataFolder();
    if (!folder) {
        if (error) *error = "the OS names no folder for the user's app data";
        return std::nullopt;
    }
    if (!org.empty()) *folder /= fromUtf8(org);
    *folder /= fromUtf8(app);
    std::error_code ec;
    std::filesystem::create_directories(*folder, ec);
    if (!std::filesystem::is_directory(*folder)) {
        if (error) *error = ec ? ec.message() : "not a folder";
        return std::nullopt;
    }
    return folder;
}

} // namespace imlui::platform
