// Module wrapper around what the OS says and does about the app's runtime permissions: on Android, imlui's activity
// (ImluiActivity: permissionStates(), requestPermissions(), openAppSettings(), permissionRequestInFlight(), and the
// native method nativePermissionsResult it calls when its dialog closes), with SDL's SDL_RequestAndroidPermission as
// the fallback for an activity of the app's own; on Windows, the privacy settings that block the camera, the
// microphone or the location (the CapabilityAccessManager's consent store in the registry) and the settings pages
// (ImGui's open-in-shell function, which the window backend gives SDL's). SDL, JNI and Win32 only here. The names, the statuses and their rules are
// imlui.runtime.permissions'; imlui.app.permissions drives this module.
//
// Main thread (on Android SDL's thread: JNI calls the activity from it), but the result handler: it is called on
// Android's UI thread (nativePermissionsResult) or, in the fallback, on whatever thread SDL's callback comes.
module;

#if defined(__ANDROID__)
#include <SDL3/SDL.h>
#include <jni.h>
#endif
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // RegGetValueW (advapi32)
#endif

#include "imgui.h"

export module imlui.platform.permissions;

import std;

import imlui.log;

export namespace imlui::platform {

/// The request code ImluiActivity's permission dialog uses (ImluiActivity.REQUEST_PERMISSIONS): the test
/// android.constants checks the Java side agrees.
inline constexpr std::uint32_t androidPermissionsRequestCode = 0x494D;
/// ImluiActivity's methods this module calls: `int[] permissionStates(String[])`, `boolean
/// requestPermissions(String[])`, `void openAppSettings()`, `boolean permissionRequestInFlight()`.
inline constexpr std::string_view androidPermissionStatesMethod = "permissionStates";
inline constexpr std::string_view androidRequestPermissionsMethod = "requestPermissions";
inline constexpr std::string_view androidOpenAppSettingsMethod = "openAppSettings";
inline constexpr std::string_view androidPermissionRequestInFlightMethod = "permissionRequestInFlight";

/// The Android SDK level the app runs on (SDL_GetAndroidSDKVersion()); 0 elsewhere.
[[nodiscard]] int androidSdkVersion();
/// The state of each of `permissions` (android.permission.X), in ImluiActivity's numbers: 0 granted, 1 prompt,
/// 2 denied, 3 blocked, 4 undeclared (not in the manifest). Without ImluiActivity: granted when the activity's
/// checkSelfPermission() says so, else denied once a request of this process was refused, else prompt. Empty
/// elsewhere than on Android.
[[nodiscard]] std::vector<int> androidPermissionStates(std::span<const std::string> permissions);
/// Shows the system's dialog for `permissions` together. False when it can't (one is up already, not on Android):
/// then no result follows. Otherwise the result handler is called once the dialog closes.
bool androidRequestPermissions(std::span<const std::string> permissions);
/// Opens the app's page of the system settings (ImluiActivity.openAppSettings()). False when it can't.
bool androidOpenAppSettings();
/// Whether a request of androidRequestPermissions() is still in flight: its dialog up, or its result still to come
/// (ImluiActivity.permissionRequestInFlight(), which turns false only after the result handler was called; in the
/// fallback, SDL's callbacks still to come). nullopt when it can't tell (no activity), and elsewhere than on Android.
[[nodiscard]] std::optional<bool> androidPermissionRequestInFlight();

/// Whether a Windows privacy setting denies the capability `store` (a key under
/// CapabilityAccessManager\ConsentStore: "webcam", "microphone", "location"): for the whole machine (HKLM), for the
/// user, or for the user's desktop apps (HKCU, and its NonPackaged key). False elsewhere than on Windows.
[[nodiscard]] bool windowsConsentDenied(std::string_view store);
/// Opens `uri` with the OS (ImGui's Platform_OpenInShellFn): a settings page. False when it can't.
bool openSettingsUri(std::string_view uri);

/// Sets the function called when a permission dialog closes (nullptr: none). It is called on another thread than the
/// main one (Android's UI thread, or SDL's callback's): it must post to the main thread. Set it once, before any
/// request.
void setPermissionsResultHandler(void (*handler)());

} // namespace imlui::platform

#if defined(__ANDROID__)
extern "C" JNIEXPORT void JNICALL Java_org_imlui_ImluiActivity_nativePermissionsResult(JNIEnv* env, jclass cls);
#endif

module :private;

namespace imlui::platform {

namespace {

std::atomic<void (*)()> resultHandler{nullptr};

[[maybe_unused]] void reportResult() {
    if (auto* handler = resultHandler.load()) handler();
}

#if defined(__ANDROID__)

/// The fallback for an activity that isn't imlui's (no permissionStates()): SDL_RequestAndroidPermission per
/// permission. What its callbacks said, and how many of the current request's are still to come. Its callbacks may come
/// on another thread.
struct Fallback {
    std::mutex mutex;
    std::set<std::string, std::less<>> refused; ///< refused in this process (cleared when granted later)
    int outstanding = 0;
};
Fallback& fallback() {
    static Fallback f;
    return f;
}

/// Reports under the lock: once androidPermissionRequestInFlight() says false, the result was reported.
void fallbackResult(void*, const char* permission, bool granted) {
    Fallback& f = fallback();
    const std::scoped_lock lock{f.mutex};
    if (permission) {
        if (granted)
            f.refused.erase(std::string{permission});
        else
            f.refused.emplace(permission);
    }
    if (f.outstanding > 0 && --f.outstanding == 0) reportResult();
}

/// An activity's method on the frame loop's thread: the JNI environment, the activity (a local reference) and the
/// method's ID (nullptr when the activity has none: its NoSuchMethodError is cleared). Releases the references.
class ActivityCall {
public:
    ActivityCall(std::string_view method, const char* signature) {
        m_env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!m_env) return;
        m_activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!m_activity) return;
        m_type = m_env->GetObjectClass(m_activity);
        const std::string name{method};
        m_method = m_type ? m_env->GetMethodID(m_type, name.c_str(), signature) : nullptr;
        if (!m_method) m_env->ExceptionClear(); // NoSuchMethodError: an activity of the app's own
    }
    ~ActivityCall() {
        if (!m_env) return;
        if (m_type) m_env->DeleteLocalRef(m_type);
        if (m_activity) m_env->DeleteLocalRef(m_activity);
    }
    ActivityCall(const ActivityCall&) = delete;
    ActivityCall& operator=(const ActivityCall&) = delete;
    ActivityCall(ActivityCall&&) = delete;
    ActivityCall& operator=(ActivityCall&&) = delete;

    [[nodiscard]] JNIEnv* env() const { return m_env; }
    [[nodiscard]] jobject activity() const { return m_activity; }
    [[nodiscard]] jclass type() const { return m_type; }
    [[nodiscard]] jmethodID method() const { return m_method; }
    /// Whether the last call threw: described to logcat and cleared.
    [[nodiscard]] bool threw(std::string_view what) const {
        if (!m_env->ExceptionCheck()) return false;
        m_env->ExceptionDescribe();
        m_env->ExceptionClear();
        log::warn("permissions: {}() threw", what);
        return true;
    }

private:
    JNIEnv* m_env = nullptr;
    jobject m_activity = nullptr;
    jclass m_type = nullptr;
    jmethodID m_method = nullptr;
};

/// A Java String[] of `strings` (a local reference), or nullptr.
jobjectArray stringArray(JNIEnv* env, std::span<const std::string> strings) {
    jclass stringType = env->FindClass("java/lang/String");
    if (!stringType) {
        env->ExceptionClear();
        return nullptr;
    }
    jobjectArray array = env->NewObjectArray(static_cast<jsize>(strings.size()), stringType, nullptr);
    env->DeleteLocalRef(stringType);
    if (!array) {
        env->ExceptionClear();
        return nullptr;
    }
    for (std::size_t i = 0; i < strings.size(); ++i) {
        jstring s = env->NewStringUTF(strings[i].c_str());
        env->SetObjectArrayElement(array, static_cast<jsize>(i), s);
        if (s) env->DeleteLocalRef(s);
    }
    return array;
}

/// The fallback's states: Context.checkSelfPermission() (granted or not), and what SDL's callbacks said.
std::vector<int> fallbackStates(const ActivityCall& call, std::span<const std::string> permissions) {
    std::vector<int> states(permissions.size(), 1);
    JNIEnv* env = call.env();
    jmethodID check = env->GetMethodID(call.type(), "checkSelfPermission", "(Ljava/lang/String;)I");
    if (!check) env->ExceptionClear();
    Fallback& f = fallback();
    const std::scoped_lock lock{f.mutex};
    for (std::size_t i = 0; i < permissions.size(); ++i) {
        if (check) {
            jstring s = env->NewStringUTF(permissions[i].c_str());
            const jint r = env->CallIntMethod(call.activity(), check, s);
            if (s) env->DeleteLocalRef(s);
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
            } else if (r == 0) { // PackageManager.PERMISSION_GRANTED
                states[i] = 0;
                continue;
            }
        }
        if (f.refused.contains(permissions[i])) states[i] = 2;
    }
    return states;
}

#endif

} // namespace

int androidSdkVersion() {
#if defined(__ANDROID__)
    return SDL_GetAndroidSDKVersion();
#else
    return 0;
#endif
}

std::vector<int> androidPermissionStates([[maybe_unused]] std::span<const std::string> permissions) {
#if defined(__ANDROID__)
    const ActivityCall call{androidPermissionStatesMethod, "([Ljava/lang/String;)[I"};
    if (!call.env() || !call.activity()) return std::vector<int>(permissions.size(), 1);
    if (!call.method()) return fallbackStates(call, permissions);
    JNIEnv* env = call.env();
    std::vector<int> states(permissions.size(), 1);
    jobjectArray names = stringArray(env, permissions);
    if (!names) return states;
    auto* array = static_cast<jintArray>(env->CallObjectMethod(call.activity(), call.method(), names));
    if (!call.threw(androidPermissionStatesMethod) && array) {
        const jsize n = env->GetArrayLength(array);
        if (static_cast<std::size_t>(n) == permissions.size()) {
            std::vector<jint> values(permissions.size());
            env->GetIntArrayRegion(array, 0, n, values.data());
            for (std::size_t i = 0; i < values.size(); ++i)
                states[i] = static_cast<int>(values[i]);
        } else {
            log::warn("permissions: {}() returned {} states for {} permissions", androidPermissionStatesMethod, n,
                      permissions.size());
        }
    }
    if (array) env->DeleteLocalRef(array);
    env->DeleteLocalRef(names);
    return states;
#else
    return {};
#endif
}

bool androidRequestPermissions([[maybe_unused]] std::span<const std::string> permissions) {
#if defined(__ANDROID__)
    if (permissions.empty()) return false;
    const ActivityCall call{androidRequestPermissionsMethod, "([Ljava/lang/String;)Z"};
    if (!call.env() || !call.activity()) return false;
    if (!call.method()) {
        Fallback& f = fallback();
        {
            const std::scoped_lock lock{f.mutex};
            if (f.outstanding > 0) return false; // one at a time, as ImluiActivity's
            f.outstanding = static_cast<int>(permissions.size());
        }
        bool any = false;
        for (const std::string& p : permissions) {
            if (SDL_RequestAndroidPermission(p.c_str(), &fallbackResult, nullptr)) {
                any = true;
                continue;
            }
            // Not submitted: no callback for this one.
            log::warn("permissions: SDL_RequestAndroidPermission({}) failed: {}", p, SDL_GetError());
            const std::scoped_lock lock{f.mutex};
            if (f.outstanding > 0 && --f.outstanding == 0 && any) reportResult();
        }
        return any;
    }
    JNIEnv* env = call.env();
    jobjectArray names = stringArray(env, permissions);
    if (!names) return false;
    const jboolean shown = env->CallBooleanMethod(call.activity(), call.method(), names);
    env->DeleteLocalRef(names);
    if (call.threw(androidRequestPermissionsMethod)) return false;
    return shown == JNI_TRUE;
#else
    return false;
#endif
}

bool androidOpenAppSettings() {
#if defined(__ANDROID__)
    const ActivityCall call{androidOpenAppSettingsMethod, "()V"};
    if (!call.env() || !call.activity()) return false;
    if (!call.method()) {
        log::warn("permissions: the activity has no {}() (not an ImluiActivity): no settings page",
                  androidOpenAppSettingsMethod);
        return false;
    }
    call.env()->CallVoidMethod(call.activity(), call.method());
    return !call.threw(androidOpenAppSettingsMethod);
#else
    return false;
#endif
}

std::optional<bool> androidPermissionRequestInFlight() {
#if defined(__ANDROID__)
    const ActivityCall call{androidPermissionRequestInFlightMethod, "()Z"};
    if (!call.env() || !call.activity()) return std::nullopt;
    if (!call.method()) {
        Fallback& f = fallback();
        const std::scoped_lock lock{f.mutex};
        return f.outstanding > 0;
    }
    const jboolean inFlight = call.env()->CallBooleanMethod(call.activity(), call.method());
    if (call.threw(androidPermissionRequestInFlightMethod)) return std::nullopt;
    return inFlight == JNI_TRUE;
#else
    return std::nullopt;
#endif
}

bool windowsConsentDenied([[maybe_unused]] std::string_view store) {
#if defined(_WIN32)
    const std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\" +
                             std::wstring(store.begin(), store.end());
    const auto denies = [](HKEY root, const std::wstring& path) {
        std::array<wchar_t, 32> value{};
        auto size = static_cast<DWORD>(sizeof(value) - sizeof(wchar_t));
        if (RegGetValueW(root, path.c_str(), L"Value", RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
            return false;
        return std::wstring_view{value.data()} == L"Deny";
    };
    return denies(HKEY_LOCAL_MACHINE, key) || denies(HKEY_CURRENT_USER, key) ||
           denies(HKEY_CURRENT_USER, key + L"\\NonPackaged");
#else
    return false;
#endif
}

bool openSettingsUri(std::string_view uri) {
    ImGuiContext* context = ImGui::GetCurrentContext();
    const auto open = context ? ImGui::GetPlatformIO().Platform_OpenInShellFn : nullptr;
    if (open && open(context, std::string{uri}.c_str())) return true;
    log::warn("permissions: couldn't open {}", uri);
    return false;
}

void setPermissionsResultHandler(void (*handler)()) { resultHandler.store(handler); }

} // namespace imlui::platform

#if defined(__ANDROID__)
// ImluiActivity's report that its permission dialog closed (onRequestPermissionsResult), on its UI thread.
extern "C" JNIEXPORT void JNICALL Java_org_imlui_ImluiActivity_nativePermissionsResult(JNIEnv*, jclass) {
    imlui::platform::reportResult();
}
#endif
