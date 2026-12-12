// imlui.features.notifications.platform on Android: NotificationManager through the feature's Java side,
// org.imlui.notifications.ImluiNotifications (android/java/ next to this feature, compiled into the APK of an app that
// links it: imlui_feature_android), which ImluiActivity makes and hands out by name (feature("notifications")). Its
// initialize(Activity, String) makes the app's channel, enabled(Activity) says whether a notification would show,
// show(Activity, String, String, String) and cancel(Activity, String) post and remove one by its tag; each is called
// through JNI from SDL's thread (the main one). A tap opens the activity with the tag and the process's run token in
// the intent's extras; ImluiNotifications calls the native method nativeNotificationTapped with the tag, on Android's
// UI thread, only when the token is this process's (a notification from an earlier run just opens the app). A tap that
// comes while no handler is installed (the activity started again in the same process, before initialize()) is kept,
// the last one only, and handed to the next initialize(). An activity that isn't imlui's, or has no such feature, has
// none of the methods: notifications are unavailable then.
//
// Strings cross as UTF-16 (NewString, GetStringChars): JNI's "UTF" functions take modified UTF-8, in which a character
// outside the BMP (an emoji in a title) is invalid.
module;

#include <SDL3/SDL.h>
#include <jni.h>

module imlui.features.notifications.platform;

import std;

import imlui.log;

namespace imlui::platform::notifications {

namespace {

/// ImluiActivity's `Feature feature(String)` (android/java/org/imlui/ImluiActivity.java), and the methods of the feature's
/// Java side this file calls, with their JNI signatures (the test android.constants checks the Java side has them):
/// `boolean initialize(Activity, String)`, `boolean enabled(Activity)`,
/// `boolean show(Activity, String, String, String)`, `void cancel(Activity, String)`.
constexpr const char* androidFeatureMethod = "feature";
constexpr const char* androidFeatureSignature = "(Ljava/lang/String;)Lorg/imlui/ImluiActivity$Feature;";
constexpr std::string_view androidInitializeNotificationsMethod = "initialize";
constexpr const char* androidInitializeNotificationsSignature = "(Landroid/app/Activity;Ljava/lang/String;)Z";
constexpr std::string_view androidNotificationsEnabledMethod = "enabled";
constexpr const char* androidNotificationsEnabledSignature = "(Landroid/app/Activity;)Z";
constexpr std::string_view androidShowNotificationMethod = "show";
constexpr const char* androidShowNotificationSignature =
    "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z";
constexpr std::string_view androidCancelNotificationMethod = "cancel";
constexpr const char* androidCancelNotificationSignature = "(Landroid/app/Activity;Ljava/lang/String;)V";

/// The tap handler, set on the main thread and called from the UI thread's tap, and the tap that came without one.
struct Taps {
    std::mutex mutex;
    TapHandler onTap;
    std::optional<std::string> pending; ///< the last tap that came without a handler
};
Taps& taps() {
    static Taps t;
    return t;
}

/// initialize() succeeded and shutdown() hasn't come since. Main thread only.
bool initialized = false;

/// UTF-8 to UTF-16; an invalid byte becomes U+FFFD.
std::u16string toUtf16(std::string_view s) {
    std::u16string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        const auto lead = static_cast<unsigned char>(s[i]);
        char32_t c = 0xFFFD;
        std::size_t length = 1;
        if (lead < 0x80) {
            c = lead;
        } else if ((lead & 0xE0) == 0xC0) {
            length = 2;
            c = lead & 0x1Fu;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
            c = lead & 0x0Fu;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
            c = lead & 0x07u;
        } else {
            length = 0; // a stray continuation byte or an invalid lead
        }
        bool valid = length > 0 && i + length <= s.size();
        for (std::size_t k = 1; valid && k < length; ++k) {
            const auto next = static_cast<unsigned char>(s[i + k]);
            if ((next & 0xC0) != 0x80) {
                valid = false;
            } else {
                c = (c << 6) | (next & 0x3Fu);
            }
        }
        if (!valid || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
            out.push_back(u'�');
            ++i;
            continue;
        }
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (c & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(c));
        }
        i += length;
    }
    return out;
}

/// UTF-16 to UTF-8; a lone surrogate becomes U+FFFD.
std::string toUtf8(std::u16string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            ++i;
        } else if (c >= 0xD800 && c <= 0xDFFF) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (c >> 6)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (c >> 12)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (c >> 18)));
            out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

/// A Java String of `s` (a local reference), or nullptr.
jstring javaString(JNIEnv* env, std::string_view s) {
    const std::u16string utf16 = toUtf16(s);
    jstring string = env->NewString(reinterpret_cast<const jchar*>(utf16.data()), static_cast<jsize>(utf16.size()));
    if (!string) env->ExceptionClear(); // OutOfMemoryError
    return string;
}

/// One of the feature's Java methods, on SDL's thread: the JNI environment, the activity and the feature's object (local
/// references) and the method's ID (nullptr when there is none: an activity that isn't ImluiActivity, an APK without
/// the feature's Java side; its NoSuchMethodError is cleared). Releases the references.
class ActivityCall {
public:
    ActivityCall(std::string_view method, const char* signature) : m_name{method} {
        m_env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!m_env) return;
        m_activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!m_activity) return;
        jclass activityType = m_env->GetObjectClass(m_activity);
        jmethodID feature = activityType ? m_env->GetMethodID(activityType, androidFeatureMethod, androidFeatureSignature)
                                         : nullptr;
        if (activityType) m_env->DeleteLocalRef(activityType);
        if (!feature) {
            m_env->ExceptionClear(); // NoSuchMethodError: an activity of the app's own
            return;
        }
        jstring name = m_env->NewStringUTF("notifications");
        if (!name) {
            m_env->ExceptionClear();
            return;
        }
        m_feature = m_env->CallObjectMethod(m_activity, feature, name);
        m_env->DeleteLocalRef(name);
        if (m_env->ExceptionCheck()) {
            m_env->ExceptionClear();
            m_feature = nullptr;
        }
        if (!m_feature) return;
        m_type = m_env->GetObjectClass(m_feature);
        const std::string methodName{method};
        m_method = m_type ? m_env->GetMethodID(m_type, methodName.c_str(), signature) : nullptr;
        if (!m_method) m_env->ExceptionClear();
    }
    ~ActivityCall() {
        if (!m_env) return;
        if (m_type) m_env->DeleteLocalRef(m_type);
        if (m_feature) m_env->DeleteLocalRef(m_feature);
        if (m_activity) m_env->DeleteLocalRef(m_activity);
    }
    ActivityCall(const ActivityCall&) = delete;
    ActivityCall& operator=(const ActivityCall&) = delete;
    ActivityCall(ActivityCall&&) = delete;
    ActivityCall& operator=(ActivityCall&&) = delete;

    /// The activity has the method.
    [[nodiscard]] bool ok() const { return m_method != nullptr; }
    [[nodiscard]] JNIEnv* env() const { return m_env; }
    [[nodiscard]] jobject activity() const { return m_activity; }
    /// The feature's Java object, whose method() this is.
    [[nodiscard]] jobject feature() const { return m_feature; }
    [[nodiscard]] jmethodID method() const { return m_method; }
    /// Whether the last call threw: described to logcat and cleared.
    [[nodiscard]] bool threw() const {
        if (!m_env->ExceptionCheck()) return false;
        m_env->ExceptionDescribe();
        m_env->ExceptionClear();
        log::warn("notifications: {}() threw", m_name);
        return true;
    }

private:
    std::string_view m_name;
    JNIEnv* m_env = nullptr;
    jobject m_activity = nullptr;
    jobject m_feature = nullptr;
    jclass m_type = nullptr;
    jmethodID m_method = nullptr;
};

/// Hands `tag` to the handler, or keeps it for the next initialize() when there is none.
void reportTap(std::string tag) {
    TapHandler handler;
    {
        Taps& t = taps();
        const std::scoped_lock lock{t.mutex};
        if (!t.onTap) {
            t.pending = std::move(tag);
            return;
        }
        handler = t.onTap;
    }
    handler(std::move(tag));
}

} // namespace

bool initialize(const AppIdentity& app, TapHandler onTap) {
    initialized = false;
    const ActivityCall call{androidInitializeNotificationsMethod, androidInitializeNotificationsSignature};
    if (!call.ok()) {
        log::warn("notifications: no {}() (the activity isn't an ImluiActivity, or its APK lacks the feature's Java "
                  "side): no notifications",
                  androidInitializeNotificationsMethod);
        return false;
    }
    JNIEnv* env = call.env();
    jstring name = javaString(env, app.displayName);
    if (!name) return false;
    const jboolean made = env->CallBooleanMethod(call.feature(), call.method(), call.activity(), name);
    env->DeleteLocalRef(name);
    if (call.threw() || made != JNI_TRUE) return false;
    initialized = true;

    std::optional<std::string> pending;
    {
        Taps& t = taps();
        const std::scoped_lock lock{t.mutex};
        t.onTap = onTap;
        pending = std::exchange(t.pending, std::nullopt);
    }
    if (pending && onTap) onTap(std::move(*pending));
    return true;
}

void shutdown() {
    initialized = false;
    Taps& t = taps();
    const std::scoped_lock lock{t.mutex};
    t.onTap = nullptr;
}

Availability availability() {
    if (!initialized) return Availability::Unavailable;
    const ActivityCall call{androidNotificationsEnabledMethod, androidNotificationsEnabledSignature};
    if (!call.ok()) return Availability::Unavailable;
    const jboolean enabled = call.env()->CallBooleanMethod(call.feature(), call.method(), call.activity());
    if (call.threw()) return Availability::Unavailable;
    return enabled == JNI_TRUE ? Availability::Available : Availability::Blocked;
}

bool show(const Notification& n) {
    if (!initialized) return false;
    const ActivityCall call{androidShowNotificationMethod, androidShowNotificationSignature};
    if (!call.ok()) return false;
    JNIEnv* env = call.env();
    jstring tag = javaString(env, n.tag);
    jstring title = javaString(env, n.title);
    jstring text = javaString(env, n.text);
    jboolean shown = JNI_FALSE;
    if (tag && title && text) shown = env->CallBooleanMethod(call.feature(), call.method(), call.activity(), tag, title, text);
    const bool threw = call.threw();
    for (jstring s : {tag, title, text})
        if (s) env->DeleteLocalRef(s);
    return !threw && shown == JNI_TRUE;
}

void cancel(std::string_view tag) {
    if (!initialized) return;
    const ActivityCall call{androidCancelNotificationMethod, androidCancelNotificationSignature};
    if (!call.ok()) return;
    JNIEnv* env = call.env();
    jstring t = javaString(env, tag);
    if (!t) return;
    env->CallVoidMethod(call.feature(), call.method(), call.activity(), t);
    (void)call.threw();
    env->DeleteLocalRef(t);
}

void dropConnection() {}

} // namespace imlui::platform::notifications

// ImluiNotifications' report of a tap on a notification this process showed (its run token matched), on the UI thread:
// exported by name (android/libmain.map keeps Java_org_imlui_*), which Java looks up.
extern "C" JNIEXPORT void JNICALL
Java_org_imlui_notifications_ImluiNotifications_nativeNotificationTapped(JNIEnv* env, jclass, jstring tag);

extern "C" JNIEXPORT void JNICALL
Java_org_imlui_notifications_ImluiNotifications_nativeNotificationTapped(JNIEnv* env, jclass, jstring tag) {
    if (!tag) return;
    const jsize length = env->GetStringLength(tag);
    const jchar* chars = env->GetStringChars(tag, nullptr);
    if (!chars) {
        env->ExceptionClear();
        return;
    }
    std::string utf8 = imlui::platform::notifications::toUtf8(
        std::u16string_view{reinterpret_cast<const char16_t*>(chars), static_cast<std::size_t>(length)});
    env->ReleaseStringChars(tag, chars);
    imlui::platform::notifications::reportTap(std::move(utf8));
}
