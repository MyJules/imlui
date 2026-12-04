// Module wrapper around what the OS says about an app's colors: its light or dark mode (SDL_GetSystemTheme), and on
// Android 12 (API 31) and later the dynamic color palettes (Material You), which imlui's activity reads from the
// system's resources (android.R.color.system_accent1_0 ...) and hands over through JNI. SDL and JNI only here (and in
// imlui.platform.window).
module;

#include <SDL3/SDL.h>
#if defined(__ANDROID__)
#include <jni.h>
#endif

export module imlui.platform.system_appearance;

import std;

import imlui.log;

export namespace imlui::platform {

/// What the OS says about the app's colors.
struct SystemAppearance {
    /// The OS is in dark mode; nothing when it doesn't say (or SDL's video isn't initialized).
    std::optional<bool> dark;
    /// Android 12 and later: the five system tonal palettes, 13 stops each, as 0xAARRGGBB (accent1, accent2, accent3,
    /// neutral1, neutral2; each 0, 10, 50, 100, 200, ..., 900, 1000). Empty elsewhere, and when the activity isn't
    /// imlui's (ImluiActivity or a subclass).
    std::vector<std::uint32_t> palettes;
};

/// The method of imlui's activity that returns the palettes (ImluiActivity.getSystemPalettes(), `()[I`), and how many
/// colors it returns: the test android.constants checks the Java side agrees.
inline constexpr std::string_view androidSystemPalettesMethod = "getSystemPalettes";
inline constexpr std::size_t androidSystemPalettesCount = 65;

/// Reads the system appearance now. After the window's create() (SDL's video is initialized), on the frame loop's
/// thread (on Android SDL's thread: JNI calls the activity from it).
[[nodiscard]] SystemAppearance readSystemAppearance();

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

} // namespace

SystemAppearance readSystemAppearance() {
    SystemAppearance a;
    switch (SDL_GetSystemTheme()) {
    case SDL_SYSTEM_THEME_LIGHT: a.dark = false; break;
    case SDL_SYSTEM_THEME_DARK: a.dark = true; break;
    default: break;
    }
#if defined(__ANDROID__)
    a.palettes = androidPalettes();
#endif
    return a;
}

} // namespace imlui::platform
