// Module wrapper around the files an app's package carries besides its code: on Android the APK's assets/
// (AAssetManager, reached through JNI: the application's AssetManager), where imlui_add_app puts the app's .pak
// archives in a packed build. Elsewhere an app has none (its files lie next to the executable). The NDK's asset
// manager and JNI only here (JNI also in imlui.platform.system_appearance and imlui.platform.text_input).
module;

#if defined(__ANDROID__)
#include <SDL3/SDL.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>
#endif

export module imlui.platform.app_assets;

import std;

export namespace imlui::platform {

/// Whether the platform has app assets (Android); elsewhere listAppAssets() is empty and openAppAsset() fails.
#if defined(__ANDROID__)
inline constexpr bool hasAppAssets = true;
#else
inline constexpr bool hasAppAssets = false;
#endif

/// The bytes of one asset, in place: an asset stored uncompressed in the APK is mapped from it, a compressed one is
/// inflated into memory by the asset manager. `bytes` stays valid while `owner` (or a copy of it) lives.
struct AppAsset {
    std::span<const std::byte> bytes;
    std::shared_ptr<const void> owner;
};

/// The names of the files (not the folders) in asset folder `folder` (`""`: the root of assets/), in the order the
/// package lists them. Empty when there is no such folder, or no app assets on this platform. On Android, on a thread
/// that can reach the JVM (SDL's main thread). Never throws.
[[nodiscard]] std::vector<std::string> listAppAssets(std::string_view folder);

/// Asset `name` (`imlui.pak`, `folder/file`), whole. nullopt, with the reason in `error` when given, when it doesn't
/// exist or can't be read. On Android, on a thread that can reach the JVM. Never throws.
[[nodiscard]] std::optional<AppAsset> openAppAsset(std::string_view name, std::string* error = nullptr);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

#if defined(__ANDROID__)
/// The application's asset manager, nullptr when it can't be had. Its Java object is held by a global reference that
/// is never deleted: the application lives as long as the process, and open assets must not outlive their manager
/// (AAssetManager_fromJava). Asked for once: later calls return it.
AAssetManager* assetManager() {
    static AAssetManager* const manager = [] -> AAssetManager* {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env) return nullptr;
        auto* activity = static_cast<jobject>(SDL_GetAndroidActivity()); // a local reference: deleted below
        if (!activity) return nullptr;
        AAssetManager* found = nullptr;
        jobject app = nullptr;
        jobject assets = nullptr;
        jclass activityType = env->GetObjectClass(activity);
        jmethodID getApp = env->GetMethodID(activityType, "getApplicationContext", "()Landroid/content/Context;");
        if (getApp) app = env->CallObjectMethod(activity, getApp);
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (app) {
            jclass appType = env->GetObjectClass(app);
            jmethodID getAssets = env->GetMethodID(appType, "getAssets", "()Landroid/content/res/AssetManager;");
            if (getAssets) assets = env->CallObjectMethod(app, getAssets);
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteLocalRef(appType);
        }
        if (assets) {
            jobject kept = env->NewGlobalRef(assets); // for the whole process, see above
            if (kept) found = AAssetManager_fromJava(env, kept);
            env->DeleteLocalRef(assets);
        }
        if (app) env->DeleteLocalRef(app);
        env->DeleteLocalRef(activityType);
        env->DeleteLocalRef(activity);
        return found;
    }();
    return manager;
}
#endif

} // namespace

std::vector<std::string> listAppAssets([[maybe_unused]] std::string_view folder) {
    std::vector<std::string> names;
#if defined(__ANDROID__)
    try {
        AAssetManager* manager = assetManager();
        if (!manager) return names;
        AAssetDir* dir = AAssetManager_openDir(manager, std::string{folder}.c_str());
        if (!dir) return names;
        while (const char* name = AAssetDir_getNextFileName(dir))
            names.emplace_back(name);
        AAssetDir_close(dir);
    } catch (const std::exception&) { // out of memory: what was listed so far
    }
#endif
    return names;
}

std::optional<AppAsset> openAppAsset(std::string_view name, std::string* error) {
    const auto failed = [&](std::string_view reason) -> std::optional<AppAsset> {
        if (error) *error = "asset '" + std::string{name} + "': " + std::string{reason};
        return std::nullopt;
    };
    try {
#if defined(__ANDROID__)
        AAssetManager* manager = assetManager();
        if (!manager) return failed("no asset manager (no activity, or JNI failed)");
        AAsset* asset = AAssetManager_open(manager, std::string{name}.c_str(), AASSET_MODE_BUFFER);
        if (!asset) return failed("not in the package");
        // Owned from here: closed with its last reference, which also unmaps (or frees) the buffer.
        std::shared_ptr<AAsset> owner{asset, AAsset_close};
        const void* buffer = AAsset_getBuffer(asset);
        const off64_t length = AAsset_getLength64(asset);
        if (!buffer || length < 0) return failed("can't be read");
        return AppAsset{{static_cast<const std::byte*>(buffer), static_cast<std::size_t>(length)}, std::move(owner)};
#else
        return failed("no app assets on this platform");
#endif
    } catch (const std::exception& e) {
        return failed(e.what());
    }
}

} // namespace imlui::platform
