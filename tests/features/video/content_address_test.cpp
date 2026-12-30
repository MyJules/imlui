// A content:// address the app may not open (imlui.platform.file_address), in the Android test app alone
// (android_app.cpp): only an app has the Java VM that opens one, and throws.
#include <SDL3/SDL_system.h>
#include <gtest/gtest.h>
#include <jni.h>
#include <sys/stat.h>

import std;

import imlui.platform.file_address;

using namespace imlui;

namespace {

platform::AddressedFile read(const std::string& address) {
    return platform::readFileAddress(address, {}, 1024,
                                     [](std::span<const std::byte>) -> const char* { return nullptr; });
}

/// What the process's descriptor 0 is, which every process has from its start (/dev/null for an app).
std::optional<std::pair<dev_t, ino_t>> descriptorZero() {
    struct stat about{};
    if (fstat(0, &about) != 0) return std::nullopt;
    return std::pair{about.st_dev, about.st_ino};
}

/// A new, empty item of this app's in the phone's Downloads, removed at the end.
class OwnItem {
public:
    OwnItem() {
        jclass values = m_env->FindClass("android/content/ContentValues");
        jobject named = m_env->NewObject(values, m_env->GetMethodID(values, "<init>", "()V"));
        m_env->CallVoidMethod(named, m_env->GetMethodID(values, "put", "(Ljava/lang/String;Ljava/lang/String;)V"),
                              m_env->NewStringUTF("_display_name"), m_env->NewStringUTF("imlui_content_address.txt"));
        jobject item = m_env->CallObjectMethod(
            m_resolver,
            m_env->GetMethodID(m_type, "insert", "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;"),
            uri("content://media/external_primary/downloads"), named);
        if (m_env->ExceptionCheck() || !item) {
            m_env->ExceptionDescribe();
            m_env->ExceptionClear();
            return;
        }
        auto* text = static_cast<jstring>(m_env->CallObjectMethod(
            item, m_env->GetMethodID(m_env->GetObjectClass(item), "toString", "()Ljava/lang/String;")));
        const char* chars = m_env->GetStringUTFChars(text, nullptr);
        address = chars;
        m_env->ReleaseStringUTFChars(text, chars);
    }
    ~OwnItem() {
        if (address.empty()) return;
        m_env->CallIntMethod(
            m_resolver,
            m_env->GetMethodID(m_type, "delete", "(Landroid/net/Uri;Ljava/lang/String;[Ljava/lang/String;)I"),
            uri(address.c_str()), nullptr, nullptr);
        m_env->ExceptionClear();
    }
    OwnItem(const OwnItem&) = delete;
    OwnItem& operator=(const OwnItem&) = delete;

    std::string address; ///< empty: there is none

private:
    jobject uri(const char* text) {
        jclass type = m_env->FindClass("android/net/Uri");
        return m_env->CallStaticObjectMethod(
            type, m_env->GetStaticMethodID(type, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"),
            m_env->NewStringUTF(text));
    }

    JNIEnv* m_env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    jclass m_type = m_env->FindClass("android/content/ContentResolver");
    jobject m_resolver = [this] {
        auto* activity = static_cast<jobject>(SDL_GetAndroidActivity());
        return m_env->CallObjectMethod(activity,
                                       m_env->GetMethodID(m_env->GetObjectClass(activity), "getContentResolver",
                                                          "()Landroid/content/ContentResolver;"));
    }();
};

} // namespace

/// Android throws a SecurityException for the contacts, which this app has no permission to read. Read through SDL that
/// was a file with descriptor 0, which it closed, and the exception stayed pending on the thread.
TEST(ContentAddress, OneThatMayNotBeReadClosesNothing) {
    const auto before = descriptorZero();
    ASSERT_TRUE(before);
    const auto refused = read("content://com.android.contacts/contacts/1/photo");
    EXPECT_EQ(refused.outcome, platform::AddressedFile::Outcome::Refused);
    EXPECT_TRUE(refused.problem.contains("ermission")) << refused.problem; // Java's words
    EXPECT_EQ(descriptorZero(), before);
    auto* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    ASSERT_TRUE(env);
    EXPECT_FALSE(env->ExceptionCheck());
    env->ExceptionClear();
}

TEST(ContentAddress, SaysThatNothingHasIt) {
    const auto missing = read("content://nothing.of.the.kind/x");
    EXPECT_EQ(missing.outcome, platform::AddressedFile::Outcome::Refused);
    EXPECT_NE(missing.problem, "");
}

TEST(ContentAddress, IsWrittenFromItsStartAndRead) {
    const OwnItem item;
    ASSERT_NE(item.address, "");
    for (const std::string text : {"a longer text", "short"}) {
        auto file = platform::ContentFile::open(item.address, platform::ContentFile::Purpose::Write);
        ASSERT_TRUE(file) << file.error();
        EXPECT_EQ(file->writeAndClose(text), "");
        const auto had = read(item.address);
        ASSERT_EQ(had.outcome, platform::AddressedFile::Outcome::Read) << had.problem;
        EXPECT_EQ(std::string(reinterpret_cast<const char*>(had.bytes.data()), had.bytes.size()), text);
        EXPECT_TRUE(had.stamp);
    }
}
