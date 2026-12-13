// What SDL knows of the system, for the core (imlui.platform.os_services): the clipboard, the app's folder, the user's
// languages and formats, the light or dark mode; and the changes of the appearance settings SDL doesn't report.
//
// In a browser SDL's clipboard is the process's own. What the app puts there goes to the system's too, and the system's
// comes in when the user pastes with the keyboard (web/imlui.lib.js): a page can't read it at another time without the
// browser asking the user, so clipboardText() is the last text copied or pasted here.
module;

#include <SDL3/SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h> // SetWindowSubclass: the settings' change messages
#elif defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
// web/imlui.lib.js
extern "C" {
void imlui_web_copy(const char* text);
void imlui_web_listen();
void imlui_web_watch_accessibility();
}
#endif

export module imlui.platform.sdl_services;

import std;

import imlui.log;
import imlui.platform.os_services;

export namespace imlui::platform {

/// SDL's functions, for setOsServices() once its video is initialized.
[[nodiscard]] OsServices sdlServices();

/// Makes `window` send an SDL_EVENT_SYSTEM_THEME_CHANGED when the motion or contrast setting changes too (SDL sends it
/// for the light or dark mode only). On Android they change while the app is in the background, so it is enough to read
/// them when it is back.
void watchSystemAppearance(SDL_Window* window);

} // namespace imlui::platform

module :private;

#if defined(__EMSCRIPTEN__)
/// Called by web/imlui.lib.js: the user pastes `text`; the key that does it follows.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_pasted(const char* text) {
    if (SDL_WasInit(SDL_INIT_VIDEO)) SDL_SetClipboardText(text);
}

/// The page's motion or contrast preference changed.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_accessibility_changed() {
    SDL_Event event{};
    event.type = SDL_EVENT_SYSTEM_THEME_CHANGED;
    SDL_PushEvent(&event);
}
#endif

namespace imlui::platform {

namespace {

std::string sdlClipboardText() {
    const std::unique_ptr<char, decltype(&SDL_free)> text{SDL_GetClipboardText(), &SDL_free}; // "" on an error
    return text ? text.get() : "";
}

bool setSdlClipboardText(const std::string& text) {
    if (SDL_SetClipboardText(text.c_str())) {
#if defined(__EMSCRIPTEN__)
        imlui_web_copy(text.c_str());
#endif
        return true;
    }
    log::warn("clipboard: {}", SDL_GetError());
    return false;
}

std::optional<bool> sdlDarkMode() {
    switch (SDL_GetSystemTheme()) {
    case SDL_SYSTEM_THEME_LIGHT: return false;
    case SDL_SYSTEM_THEME_DARK: return true;
    default: return std::nullopt;
    }
}

std::vector<std::string> sdlLanguages() {
    std::vector<std::string> tags;
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    if (!locales) return tags;
    for (int i = 0; i < count; ++i) {
        std::string tag = locales[i]->language;
        if (locales[i]->country) tag += "-" + std::string{locales[i]->country};
        tags.push_back(std::move(tag));
    }
    SDL_free(locales);
    return tags;
}

DatePreferences sdlDates() {
    DatePreferences p;
    SDL_DateFormat date{};
    SDL_TimeFormat time{};
    if (SDL_GetDateTimeLocalePreferences(&date, &time)) {
        p.order = date == SDL_DATE_FORMAT_YYYYMMDD   ? DatePreferences::Order::YearMonthDay
                  : date == SDL_DATE_FORMAT_DDMMYYYY ? DatePreferences::Order::DayMonthYear
                                                     : DatePreferences::Order::MonthDayYear;
        p.hour24 = time == SDL_TIME_FORMAT_24HR;
    }
    return p;
}

std::optional<std::filesystem::path> sdlPrefPath(const std::string& org, const std::string& app, std::string* error) {
    char* path = SDL_GetPrefPath(org.c_str(), app.c_str());
    if (!path) {
        if (error) *error = SDL_GetError();
        return std::nullopt;
    }
    const std::string_view utf8{path};
    std::filesystem::path folder{std::u8string{utf8.begin(), utf8.end()}};
    SDL_free(path);
    if (!folder.has_filename()) folder = folder.parent_path(); // SDL ends it with a separator
    return folder;
}

#if defined(_WIN32)
/// Posts the change event for the messages Windows sends every window when the user switches animations or a contrast
/// theme. Posted, not handled here: the message may come in the middle of a frame.
LRESULT CALLBACK appearanceProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, appearanceProc, id);
    if (msg == WM_SYSCOLORCHANGE ||
        (msg == WM_SETTINGCHANGE && (wparam == SPI_SETCLIENTAREAANIMATION || wparam == SPI_SETHIGHCONTRAST))) {
        SDL_Event event{};
        event.type = SDL_EVENT_SYSTEM_THEME_CHANGED;
        SDL_PushEvent(&event);
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}
#endif

} // namespace

OsServices sdlServices() {
    OsServices s{.clipboardText = sdlClipboardText,
                 .setClipboardText = setSdlClipboardText,
                 .hasClipboardText = [] { return SDL_HasClipboardText(); },
                 .darkMode = sdlDarkMode,
                 .languages = sdlLanguages,
                 .dates = sdlDates,
                 .prefPath = sdlPrefPath};
#if defined(__EMSCRIPTEN__)
    s.useClipboard = imlui_web_listen;
#endif
    return s;
}

void watchSystemAppearance([[maybe_unused]] SDL_Window* window) {
#if defined(_WIN32)
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (hwnd) SetWindowSubclass(hwnd, appearanceProc, 2, 0); // 1: the borderless frame's (imlui.platform.sdl_window)
#elif defined(__EMSCRIPTEN__)
    imlui_web_watch_accessibility();
#endif
}

} // namespace imlui::platform
