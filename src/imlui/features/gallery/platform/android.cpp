// imlui.features.gallery.platform on Android: MediaStore, the phone's shared pictures and videos, through the feature's
// Java side, org.imlui.gallery.ImluiGallery (android/java/ next to this feature, compiled into the APK of an app that
// links it: imlui_feature_android), which ImluiActivity makes and hands out by name (feature("gallery")). An item is
// inserted pending, which hides it from other apps, written through its file descriptor, and published. All on a worker
// thread, which SDL attaches to Java.
//
// Strings cross as UTF-16: JNI's "UTF" functions take modified UTF-8, in which an emoji in a name is invalid.
module;

#include <SDL3/SDL.h>
#include <errno.h>
#include <jni.h>
#include <unistd.h>

module imlui.features.gallery.platform;

import std;

namespace imlui::gallery {

namespace {

namespace fs = std::filesystem;

/// ImluiActivity's `Feature feature(String)` (android/java/org/imlui/ImluiActivity.java), and the methods of the feature's
/// Java side this file calls, with their JNI signatures (the test android.constants checks the Java side has them).
constexpr const char* androidGalleryFeatureSignature = "(Ljava/lang/String;)Lorg/imlui/ImluiActivity$Feature;";
constexpr const char* androidGalleryInsertMethod = "insert";
constexpr const char* androidGalleryInsertSignature =
    "(Landroid/app/Activity;ZLjava/lang/String;Ljava/lang/String;J)Ljava/lang/String;";
constexpr const char* androidGalleryOpenMethod = "open";
constexpr const char* androidGalleryOpenSignature = "(Landroid/app/Activity;Ljava/lang/String;)I";
constexpr const char* androidGalleryPublishMethod = "publish";
constexpr const char* androidGalleryPublishSignature = "(Landroid/app/Activity;Ljava/lang/String;)Ljava/lang/String;";
constexpr const char* androidGalleryDiscardMethod = "discard";
constexpr const char* androidGalleryDiscardSignature = "(Landroid/app/Activity;Ljava/lang/String;)V";

/// Calls of the feature's Java object while this lives: its local references go with it.
class GalleryJava {
public:
    GalleryJava() : m_env{static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())} {
        if (!m_env) return;
        if (m_env->PushLocalFrame(32) != 0) {
            m_env->ExceptionClear();
            m_env = nullptr;
            return;
        }
        m_activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!m_activity) return;
        // Each step only after one that threw nothing: JNI allows no other call then.
        jmethodID feature =
            m_env->GetMethodID(m_env->GetObjectClass(m_activity), "feature", androidGalleryFeatureSignature);
        if (feature) {
            jstring name = m_env->NewStringUTF("gallery");
            if (name) m_feature = m_env->CallObjectMethod(m_activity, feature, name);
        }
        if (m_env->ExceptionCheck() == JNI_TRUE) { // an activity of the app's own, without it
            m_env->ExceptionClear();
            m_feature = nullptr;
        }
        if (m_feature) m_type = m_env->GetObjectClass(m_feature);
    }
    ~GalleryJava() {
        if (m_env) m_env->PopLocalFrame(nullptr);
    }
    GalleryJava(const GalleryJava&) = delete;
    GalleryJava& operator=(const GalleryJava&) = delete;
    GalleryJava(GalleryJava&&) = delete;
    GalleryJava& operator=(GalleryJava&&) = delete;

    /// A Java String, nullptr when there is no memory (its exception waits for call()).
    [[nodiscard]] jstring string(std::string_view utf8) const {
        if (!m_feature || m_env->ExceptionCheck() == JNI_TRUE) return nullptr;
        const std::u16string text = fs::path{std::u8string{utf8.begin(), utf8.end()}}.u16string();
        return m_env->NewString(reinterpret_cast<const jchar*>(text.data()), static_cast<jsize>(text.size()));
    }
    [[nodiscard]] std::string text(jstring string) const {
        const jchar* const chars = string ? m_env->GetStringChars(string, nullptr) : nullptr;
        if (!chars) {
            m_env->ExceptionClear();
            return {};
        }
        const std::u16string wide{reinterpret_cast<const char16_t*>(chars),
                                  static_cast<std::size_t>(m_env->GetStringLength(string))};
        m_env->ReleaseStringChars(string, chars);
        const std::u8string utf8 = fs::path{wide}.u8string();
        return {utf8.begin(), utf8.end()};
    }

    /// use(environment, object, activity, method); "" or why it didn't work, in Java's words.
    template <class Use>
    [[nodiscard]] std::string call(const char* method, const char* signature, Use use) const {
        if (!m_feature) return "the app has no way to Android's gallery: its activity isn't an ImluiActivity with it";
        if (m_env->ExceptionCheck() == JNI_FALSE) {
            jmethodID id = m_env->GetMethodID(m_type, method, signature);
            if (id) use(m_env, m_feature, m_activity, id);
        }
        jthrowable thrown = m_env->ExceptionOccurred();
        if (!thrown) return {};
        m_env->ExceptionClear();
        auto* const words = static_cast<jstring>(m_env->CallObjectMethod(
            thrown, m_env->GetMethodID(m_env->GetObjectClass(thrown), "getMessage", "()Ljava/lang/String;")));
        const bool silent = m_env->ExceptionCheck() == JNI_TRUE;
        if (silent) m_env->ExceptionClear();
        std::string why = silent ? std::string{} : text(words);
        return why.empty() ? "Android's gallery refused it" : why;
    }

private:
    JNIEnv* m_env = nullptr;
    jobject m_activity = nullptr;
    jobject m_feature = nullptr;
    jclass m_type = nullptr;
};

class PendingItem final : public ItemWriter {
public:
    explicit PendingItem(std::string album) : m_album{std::move(album)} {}
    ~PendingItem() override {
        closeFile();
        if (m_address.empty() || m_published) return;
        const GalleryJava java;
        jstring address = java.string(m_address);
        // What it leaves when that fails is pending, which only this app sees, and Android's to remove.
        static_cast<void>(java.call(androidGalleryDiscardMethod, androidGalleryDiscardSignature,
                                    [&](JNIEnv* env, jobject gallery, jobject activity, jmethodID discard) {
                                        env->CallVoidMethod(gallery, discard, activity, address);
                                    }));
    }
    PendingItem(const PendingItem&) = delete;
    PendingItem& operator=(const PendingItem&) = delete;
    PendingItem(PendingItem&&) = delete;
    PendingItem& operator=(PendingItem&&) = delete;

    /// "" or why there is none.
    [[nodiscard]] std::string make(const NewItem& item) {
        const GalleryJava java;
        jstring name = java.string(item.name);
        jstring album = java.string(item.album);
        const auto made = std::chrono::duration_cast<std::chrono::milliseconds>(
                              fs::file_time_type::clock::to_sys(item.made).time_since_epoch())
                              .count();
        std::string error = java.call(
            androidGalleryInsertMethod, androidGalleryInsertSignature,
            [&](JNIEnv* env, jobject gallery, jobject activity, jmethodID insert) {
                auto* const address = static_cast<jstring>(
                    env->CallObjectMethod(gallery, insert, activity, item.kind == Kind::Video ? JNI_TRUE : JNI_FALSE,
                                          name, album, static_cast<jlong>(made)));
                if (env->ExceptionCheck() == JNI_FALSE) m_address = java.text(address);
            });
        if (!error.empty()) return error;
        jstring address = java.string(m_address);
        return java.call(androidGalleryOpenMethod, androidGalleryOpenSignature,
                         [&](JNIEnv* env, jobject gallery, jobject activity, jmethodID open) {
                             const jint file = env->CallIntMethod(gallery, open, activity, address);
                             if (env->ExceptionCheck() == JNI_FALSE) m_file = file;
                         });
    }

    std::string write(std::string_view bytes) override {
        while (!bytes.empty()) {
            const ssize_t count = ::write(m_file, bytes.data(), bytes.size());
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) return std::generic_category().message(count < 0 ? errno : EIO);
            bytes.remove_prefix(static_cast<std::size_t>(count));
        }
        return {};
    }

    std::expected<GalleryItem, std::string> finish() override {
        if (::fsync(m_file) != 0) return std::unexpected{std::generic_category().message(errno)};
        closeFile();
        const GalleryJava java;
        jstring address = java.string(m_address);
        GalleryItem item{.path = m_address, .album = m_album};
        std::string error = java.call(
            androidGalleryPublishMethod, androidGalleryPublishSignature,
            [&](JNIEnv* env, jobject gallery, jobject activity, jmethodID publish) {
                auto* const name = static_cast<jstring>(env->CallObjectMethod(gallery, publish, activity, address));
                if (env->ExceptionCheck() == JNI_FALSE) item.name = java.text(name);
            });
        if (!error.empty()) return std::unexpected{std::move(error)};
        m_published = true;
        return item;
    }

private:
    void closeFile() {
        if (m_file >= 0) ::close(m_file);
        m_file = -1;
    }

    std::string m_album;
    std::string m_address;
    int m_file = -1;
    bool m_published = false;
};

} // namespace

std::expected<std::unique_ptr<ItemWriter>, std::string> makeItem(const NewItem& item) {
    auto writer = std::make_unique<PendingItem>(item.album);
    if (std::string error = writer->make(item); !error.empty()) return std::unexpected{std::move(error)};
    return writer;
}

/// The collections are another app's files: an app's own can't be renamed into them.
std::optional<GalleryItem> moveIn(const fs::path& /*file*/, const NewItem& /*item*/) { return std::nullopt; }

} // namespace imlui::gallery
