// What SDL knows of the system, for the core (imlui.platform.os_services): the clipboard, the app's folder, the user's
// languages and formats, the light or dark mode, the characters of the keyboard layout; and the changes of the appearance settings SDL doesn't report.
//
// In a browser SDL's clipboard is the process's own. What the app puts there goes to the system's too, and the system's
// comes in when the user pastes with the keyboard (web/imlui.lib.js): a page can't read it at another time without the
// browser asking the user, so clipboardText() is the last text copied or pasted here.
module;

#include <SDL3/SDL.h>
#include "imgui.h" // ImGuiKey, for keyCharacter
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

/// The scancode of the key ImGui's SDL3 backend (imgui_impl_sdl3.cpp) reports as `key`, for a key that types a
/// character: a digit and the US layout's punctuation, which it reads by their position (the scancode), and Comma,
/// Period and Semicolon, which it reads by the character when a key types it without Shift.
SDL_Scancode imguiKeyScancode(ImGuiKey key) {
    if (key >= ImGuiKey_1 && key <= ImGuiKey_9) return static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (key - ImGuiKey_1));
    const auto typedBy = [](SDL_Keycode character, SDL_Scancode position) {
        SDL_Keymod modifiers = SDL_KMOD_NONE;
        const SDL_Scancode scancode = SDL_GetScancodeFromKey(character, &modifiers);
        return scancode != SDL_SCANCODE_UNKNOWN && modifiers == SDL_KMOD_NONE ? scancode : position;
    };
    switch (key) {
    case ImGuiKey_0: return SDL_SCANCODE_0;
    case ImGuiKey_Apostrophe: return SDL_SCANCODE_APOSTROPHE;
    case ImGuiKey_Comma: return typedBy(SDLK_COMMA, SDL_SCANCODE_COMMA);
    case ImGuiKey_Minus: return SDL_SCANCODE_MINUS;
    case ImGuiKey_Period: return typedBy(SDLK_PERIOD, SDL_SCANCODE_PERIOD);
    case ImGuiKey_Slash: return SDL_SCANCODE_SLASH;
    case ImGuiKey_Semicolon: return typedBy(SDLK_SEMICOLON, SDL_SCANCODE_SEMICOLON);
    case ImGuiKey_Equal: return SDL_SCANCODE_EQUALS;
    case ImGuiKey_LeftBracket: return SDL_SCANCODE_LEFTBRACKET;
    case ImGuiKey_Backslash: return SDL_SCANCODE_BACKSLASH;
    case ImGuiKey_RightBracket: return SDL_SCANCODE_RIGHTBRACKET;
    case ImGuiKey_GraveAccent: return SDL_SCANCODE_GRAVE;
    case ImGuiKey_Oem102: return SDL_SCANCODE_NONUSBACKSLASH;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}

std::string sdlKeyCharacter(int imguiKey, bool shift) {
    const SDL_Scancode scancode = imguiKeyScancode(static_cast<ImGuiKey>(imguiKey));
    if (scancode == SDL_SCANCODE_UNKNOWN) return "";
    const SDL_Keycode key = SDL_GetKeyFromScancode(scancode, shift ? SDL_KMOD_SHIFT : SDL_KMOD_NONE, false);
    // A keycode below SDLK_EXTENDED_MASK and SDLK_SCANCODE_MASK is the character's code point.
    if (key <= ' ' || key == SDLK_DELETE || (key & (SDLK_EXTENDED_MASK | SDLK_SCANCODE_MASK)) != 0) return "";
    char utf8[5]{};
    SDL_UCS4ToUTF8(key, utf8);
    return utf8;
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

void sdlKeepScreenOn(bool on) {
    if (!(on ? SDL_DisableScreenSaver() : SDL_EnableScreenSaver())) log::warn("keeping the screen on: {}", SDL_GetError());
}

} // namespace

OsServices sdlServices() {
    OsServices s{.clipboardText = sdlClipboardText,
                 .setClipboardText = setSdlClipboardText,
                 .hasClipboardText = [] { return SDL_HasClipboardText(); },
                 .darkMode = sdlDarkMode,
                 .languages = sdlLanguages,
                 .dates = sdlDates,
                 .prefPath = sdlPrefPath,
                 .keyCharacter = sdlKeyCharacter,
                 .keepScreenOn = sdlKeepScreenOn};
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
