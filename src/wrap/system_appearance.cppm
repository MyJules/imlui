// Module wrapper around what the OS says about how an app should look: its light or dark mode (SDL_GetSystemTheme),
// whether the user wants less motion and high contrast (Windows, Android and the web; SDL has neither), and on Android 12
// (API 31) and later the dynamic color palettes (Material You), which imlui's activity reads from the
// system's resources (android.R.color.system_accent1_0 ...) and hands over through JNI. SDL and JNI only here (and in
// imlui.platform.window).
module;

#include <SDL3/SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // SystemParametersInfoW, GetSysColor
#include <commctrl.h> // SetWindowSubclass: the settings' change messages
#elif defined(__ANDROID__)
#include <jni.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
extern "C" int imlui_web_accessibility();
extern "C" void imlui_web_watch_accessibility();
#endif

export module imlui.platform.system_appearance;

import std;

import imlui.log;

export namespace imlui::platform {

/// The colors of the OS's contrast theme, as 0xRRGGBB.
struct SystemContrastColors {
    std::uint32_t window, text;             ///< a window's background and its text
    std::uint32_t highlight, highlightText; ///< what is selected or stands out, and text on it
    std::uint32_t link, disabledText;
};

/// What the OS says about how the app should look.
struct SystemAppearance {
    /// The OS is in dark mode; nothing when it doesn't say (or SDL's video isn't initialized).
    std::optional<bool> dark;
    /// Android 12 and later: the five system tonal palettes, 13 stops each, as 0xAARRGGBB (accent1, accent2, accent3,
    /// neutral1, neutral2; each 0, 10, 50, 100, 200, ..., 900, 1000). Empty elsewhere, and when the activity isn't
    /// imlui's (ImluiActivity or a subclass).
    std::vector<std::uint32_t> palettes;
    /// The user turned animations off (Windows' "Animation effects", Android's "Remove animations", the web's
    /// prefers-reduced-motion); nothing where it isn't read (macOS, Linux).
    std::optional<bool> reducedMotion;
    /// The user wants high contrast (a Windows contrast theme, Android 14's highest contrast, the web's
    /// prefers-contrast: more and forced-colors); nothing where it isn't read.
    std::optional<bool> highContrast;
    std::optional<SystemContrastColors> contrastColors; ///< with highContrast, where the OS has them (Windows)
};

/// The method of imlui's activity that returns the palettes (ImluiActivity.getSystemPalettes(), `()[I`), and how many
/// colors it returns: the test android.constants checks the Java side agrees.
inline constexpr std::string_view androidSystemPalettesMethod = "getSystemPalettes";
inline constexpr std::size_t androidSystemPalettesCount = 65;

/// Reads the system appearance now. After the window's create() (SDL's video is initialized), on the frame loop's
/// thread (on Android SDL's thread: JNI calls the activity from it).
[[nodiscard]] SystemAppearance readSystemAppearance();

/// Makes `window` send an SDL_EVENT_SYSTEM_THEME_CHANGED when the motion or contrast setting changes too (SDL sends it
/// for the light or dark mode only). On Android they change while the app is in the background, so it is enough to read
/// them when it is back.
void watchSystemAppearance(SDL_Window* window);

/// The method of imlui's activity that returns Android's motion and contrast settings
/// (ImluiActivity.getSystemAccessibility(), `()I`), and the bits of its result.
inline constexpr std::string_view androidSystemAccessibilityMethod = "getSystemAccessibility";
inline constexpr int accessibilityReducedMotion = 1; ///< imlui_web_accessibility()'s too
inline constexpr int accessibilityHighContrast = 2;

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

#if defined(__ANDROID__)
/// The palettes from the activity (ImluiActivity.getSystemPalettes()), or empty: before Android 12 it returns null,
/// and an activity that isn't imlui's has no such method.
std::vector<std::uint32_t> androidPalettes() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return {};
    // A local reference: deleted below.
    auto* activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!activity) return {};
    std::vector<std::uint32_t> colors;
    jclass type = env->GetObjectClass(activity);
    const std::string method{androidSystemPalettesMethod};
    jmethodID get = type ? env->GetMethodID(type, method.c_str(), "()[I") : nullptr;
    if (!get) {
        env->ExceptionClear(); // NoSuchMethodError: an activity of the app's own, not derived from ImluiActivity
        log::warn("system colors: the activity has no {}() (not an ImluiActivity): no dynamic color", method);
    } else {
        auto* array = static_cast<jintArray>(env->CallObjectMethod(activity, get));
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe(); // to logcat
            env->ExceptionClear();
            log::warn("system colors: {}() threw: no dynamic color", method);
        } else if (array) {
            const jsize n = env->GetArrayLength(array);
            if (static_cast<std::size_t>(n) == androidSystemPalettesCount) {
                std::array<jint, androidSystemPalettesCount> argb{};
                env->GetIntArrayRegion(array, 0, n, argb.data());
                colors.reserve(argb.size());
                for (const jint c : argb)
                    colors.push_back(static_cast<std::uint32_t>(c));
            } else {
                log::warn("system colors: {}() returned {} colors, not {}", method, n, androidSystemPalettesCount);
            }
        }
        if (array) env->DeleteLocalRef(array);
    }
    if (type) env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return colors;
}
#endif

#if defined(__ANDROID__)
/// The bits of ImluiActivity.getSystemAccessibility(); nothing from an activity that isn't imlui's.
std::optional<int> androidAccessibility() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return std::nullopt;
    auto* activity = static_cast<jobject>(SDL_GetAndroidActivity()); // a local reference: deleted below
    if (!activity) return std::nullopt;
    std::optional<int> bits;
    jclass type = env->GetObjectClass(activity);
    const std::string method{androidSystemAccessibilityMethod};
    if (jmethodID get = type ? env->GetMethodID(type, method.c_str(), "()I") : nullptr) {
        bits = env->CallIntMethod(activity, get);
        if (env->ExceptionCheck()) bits.reset();
    }
    env->ExceptionClear(); // NoSuchMethodError, or the call's
    if (type) env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return bits;
}
#endif

#if defined(_WIN32)
std::uint32_t systemColor(int index) {
    const COLORREF c = GetSysColor(index);
    return static_cast<std::uint32_t>(GetRValue(c)) << 16 | static_cast<std::uint32_t>(GetGValue(c)) << 8 |
           static_cast<std::uint32_t>(GetBValue(c));
}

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

void watchSystemAppearance([[maybe_unused]] SDL_Window* window) {
#if defined(_WIN32)
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (hwnd) SetWindowSubclass(hwnd, appearanceProc, 2, 0); // 1: the borderless frame's (imlui.platform.window)
#elif defined(__EMSCRIPTEN__)
    imlui_web_watch_accessibility();
#endif
}

SystemAppearance readSystemAppearance() {
    SystemAppearance a;
    switch (SDL_GetSystemTheme()) {
    case SDL_SYSTEM_THEME_LIGHT: a.dark = false; break;
    case SDL_SYSTEM_THEME_DARK: a.dark = true; break;
    default: break;
    }
#if defined(__ANDROID__)
    a.palettes = androidPalettes();
    const std::optional<int> accessibility = androidAccessibility();
#elif defined(__EMSCRIPTEN__)
    const std::optional<int> accessibility = imlui_web_accessibility();
#else
    const std::optional<int> accessibility;
#endif
    if (accessibility) {
        a.reducedMotion = (*accessibility & accessibilityReducedMotion) != 0;
        a.highContrast = (*accessibility & accessibilityHighContrast) != 0;
    }
#if defined(_WIN32)
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) a.reducedMotion = !animations;
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof contrast;
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0))
        a.highContrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    if (a.highContrast == true)
        a.contrastColors = {.window = systemColor(COLOR_WINDOW),
                            .text = systemColor(COLOR_WINDOWTEXT),
                            .highlight = systemColor(COLOR_HIGHLIGHT),
                            .highlightText = systemColor(COLOR_HIGHLIGHTTEXT),
                            .link = systemColor(COLOR_HOTLIGHT),
                            .disabledText = systemColor(COLOR_GRAYTEXT)};
#endif
    return a;
}

} // namespace imlui::platform

#if defined(__EMSCRIPTEN__)
/// The page's motion or contrast preference changed (web/imlui.lib.js).
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_accessibility_changed() {
    SDL_Event event{};
    event.type = SDL_EVENT_SYSTEM_THEME_CHANGED;
    SDL_PushEvent(&event);
}
#endif
