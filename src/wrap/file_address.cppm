// The files an app names by an address of the user's instead of a resource name: a full path, or on Android the
// content:// address its file picker and its gallery give, which only the system's ContentResolver opens. What tells
// such an address from a resource name is decided here, for Image, Video, AudioPlayer and playSound alike. In a browser
// a full path is one of the page's file system in memory, where a picked file lies.
//
// Every content:// address is opened by ContentFile, never by SDL (SDL_IOFromFile, SDL_LoadFile, SDL_SaveFile): SDL
// doesn't see what Java throws for an address the app may not open (a SecurityException), takes the 0 it gets then for
// the file's descriptor and closes that, a descriptor that is somebody else's: the graphics driver's next fence has it,
// and Android ends the app when the two meet. What was thrown also stays pending on the thread, where every later open
// fails the same way.
module;

#if defined(__ANDROID__)
#include <SDL3/SDL.h>
#include <errno.h>
#include <jni.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

export module imlui.platform.file_address;

import std;

export namespace imlui::platform {

/// Whether `source` is a file's full path (`C:/music/a.ogg`, `/home/me/a.ogg`, `\\server\a.ogg`), which no resource
/// name looks like.
[[nodiscard]] bool isFullPath(std::string_view source);
/// Whether it is a `content://` address (two slashes: `content:/a.png` is a resource name). On every platform, though
/// only Android can open one.
[[nodiscard]] bool isContentAddress(std::string_view source);
/// Whether it is either: a file of the user's and not a resource.
[[nodiscard]] bool isFileAddress(std::string_view source);
/// `utf8` as a path; nullopt for bytes that aren't UTF-8.
[[nodiscard]] std::optional<std::filesystem::path> filePath(std::string_view utf8);

#if defined(__ANDROID__)
/// The file behind a content:// address, closed at the end.
class ContentFile {
public:
    enum class Purpose {
        Read,
        Write, ///< from its start, emptied
    };
    /// Any thread (it is attached to Java then). Why it can't be opened is in Java's words.
    [[nodiscard]] static std::expected<ContentFile, std::string> open(const std::string& address, Purpose purpose);

    ContentFile(ContentFile&& other) noexcept : m_number{std::exchange(other.m_number, -1)} {}
    ContentFile(const ContentFile&) = delete;
    ContentFile& operator=(const ContentFile&) = delete;
    ContentFile& operator=(ContentFile&&) = delete;
    ~ContentFile();

    /// Its descriptor, which stays this object's.
    [[nodiscard]] int number() const { return m_number; }
    /// How many bytes it read, 0 at the end, less than 0 when it can't be read on (errno).
    [[nodiscard]] std::ptrdiff_t read(std::span<std::byte> to) const;
    /// Writes them all and closes the file: "", or why not.
    [[nodiscard]] std::string writeAndClose(std::string_view bytes);

private:
    explicit ContentFile(int number) : m_number{number} {}

    int m_number;
};
#endif

/// What changes when a file does: its time (in the system's own steps: only compared) and its size.
struct FileStamp {
    std::int64_t time = 0;
    std::uint64_t size = 0;
    bool operator==(const FileStamp&) const = default;
};

/// What readFileAddress() found.
struct AddressedFile {
    enum class Outcome {
        Read,
        Unchanged, ///< the stamp is the one known: nothing was read
        Missing,   ///< there is no file at the address
        Refused,   ///< it isn't what is wanted, or can't be opened: `problem` says why
        Busy,      ///< it is there but can't be read now (held by another program, no permission): `problem` too
    };
    Outcome outcome = Outcome::Read;
    std::optional<FileStamp> stamp{}; ///< taken before the bytes; nullopt when the system doesn't tell
    std::vector<std::byte> bytes{};
    std::string problem{};
};

/// Reads the whole file at `address` (isFileAddress()). Any thread. `known`: the stamp of an earlier read, whose file
/// isn't read again. `accept` sees the first bytes (64, or the whole of a smaller file) and says why they aren't what
/// is wanted, null when they are: of another file, however large, only these are read. A file of more than `most` bytes
/// is refused, and so is what isn't a regular file (a folder, a device).
[[nodiscard]] AddressedFile readFileAddress(const std::string& address, const std::optional<FileStamp>& known,
                                            std::size_t most, const char* (*accept)(std::span<const std::byte> start));

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace fs = std::filesystem;

namespace {

using Outcome = AddressedFile::Outcome;

constexpr std::size_t startBytes = 64;

AddressedFile without(Outcome outcome, const char* problem) { return {.outcome = outcome, .problem = problem}; }

/// Fills `file` from `source`, open at its start: `source.read(to)` gives how many bytes it read, 0 at the end, less
/// than 0 when it can't be read on.
template <class Source>
void readAll(Source& source, AddressedFile& file, const std::optional<FileStamp>& known, std::size_t most,
             const char* (*accept)(std::span<const std::byte>)) {
    const auto end = [&](Outcome outcome, const char* problem) {
        file.outcome = outcome;
        file.problem = problem;
    };
    if (file.stamp && file.stamp == known) return end(Outcome::Unchanged, "");
    // The start, then the rest: a byte more than there should be finds the end. A file that grew, or didn't say its
    // size, goes on.
    std::size_t had = 0;
    std::size_t next = startBytes;
    while (had == file.bytes.size()) {
        if (had > most || (had > 0 && file.stamp && file.stamp->size > most))
            return end(Outcome::Refused, "the file is too large");
        file.bytes.resize(next);
        while (had < file.bytes.size()) {
            const std::ptrdiff_t got = source.read(std::span{file.bytes}.subspan(had));
            if (got < 0) return end(Outcome::Busy, "the file can't be read");
            if (got == 0) break;
            had += static_cast<std::size_t>(got);
        }
        if (next == startBytes) {
            if (const char* wrong = accept(std::span{file.bytes}.first(had))) return end(Outcome::Refused, wrong);
            next = std::max(file.stamp ? static_cast<std::size_t>(file.stamp->size) + 1 : 0, std::size_t{1} << 16);
        } else {
            next *= 2;
        }
    }
    file.bytes.resize(had);
}

#if defined(__ANDROID__)
/// A provider may give a pipe, which has neither.
std::optional<FileStamp> stampOf(const ContentFile& file) {
    struct stat s{};
    if (fstat(file.number(), &s) != 0 || !S_ISREG(s.st_mode)) return std::nullopt;
    return FileStamp{.time = std::int64_t{s.st_mtim.tv_sec} * 1'000'000'000 + s.st_mtim.tv_nsec,
                     .size = static_cast<std::uint64_t>(s.st_size)};
}

/// Takes back what Java threw: its message, "" when it threw nothing.
std::string takeException(JNIEnv* env) {
    jthrowable thrown = env->ExceptionOccurred();
    if (!thrown) return {};
    env->ExceptionClear();
    std::string why;
    auto* words = static_cast<jstring>(env->CallObjectMethod(
        thrown, env->GetMethodID(env->GetObjectClass(thrown), "getMessage", "()Ljava/lang/String;")));
    if (env->ExceptionCheck() == JNI_TRUE) {
        env->ExceptionClear();
    } else if (words) {
        if (const char* chars = env->GetStringUTFChars(words, nullptr)) {
            why = chars;
            env->ReleaseStringUTFChars(words, chars);
        }
    }
    return why.empty() ? "Android doesn't open it" : why;
}
#endif

struct DiskSource {
    std::ifstream in;

    std::ptrdiff_t read(std::span<std::byte> to) {
        in.read(reinterpret_cast<char*>(to.data()), static_cast<std::streamsize>(to.size()));
        return in.bad() ? -1 : static_cast<std::ptrdiff_t>(in.gcount());
    }
};

} // namespace

bool isFullPath(std::string_view source) {
    if (source.starts_with('/') || source.starts_with("\\\\")) return true;
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    return source.size() > 2 && letter(source[0]) && source[1] == ':' && (source[2] == '/' || source[2] == '\\');
}

bool isContentAddress(std::string_view source) { return source.starts_with("content://"); }

bool isFileAddress(std::string_view source) { return isFullPath(source) || isContentAddress(source); }

std::optional<fs::path> filePath(std::string_view utf8) {
    try {
        return fs::path{std::u8string{utf8.begin(), utf8.end()}};
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

#if defined(__ANDROID__)
std::expected<ContentFile, std::string> ContentFile::open(const std::string& address, Purpose purpose) {
    auto* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return std::unexpected{std::string{"there is no Java VM"}};
    if (env->PushLocalFrame(16) != 0) {
        env->ExceptionClear();
        return std::unexpected{std::string{"out of memory"}};
    }
    const auto failed = [env] { return env->ExceptionCheck() == JNI_TRUE; };
    int file = -1;
    // Each step only after one that threw nothing: JNI allows no other call then, and gives 0 for what a method that
    // threw returns, which is a descriptor's number too.
    [&] {
        auto* activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return;
        jclass context = env->FindClass("android/content/Context");
        if (failed()) return;
        jclass resolverType = env->FindClass("android/content/ContentResolver");
        if (failed()) return;
        jclass uriType = env->FindClass("android/net/Uri");
        if (failed()) return;
        jclass fileType = env->FindClass("android/os/ParcelFileDescriptor");
        if (failed()) return;
        jstring text = env->NewStringUTF(address.c_str());
        if (failed()) return;
        jstring mode = env->NewStringUTF(purpose == Purpose::Read ? "r" : "wt");
        if (failed()) return;
        jobject uri = env->CallStaticObjectMethod(
            uriType, env->GetStaticMethodID(uriType, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"), text);
        if (failed()) return;
        jobject resolver = env->CallObjectMethod(
            activity, env->GetMethodID(context, "getContentResolver", "()Landroid/content/ContentResolver;"));
        if (failed()) return;
        jobject opened = env->CallObjectMethod(
            resolver,
            env->GetMethodID(resolverType, "openFileDescriptor",
                             "(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;"),
            uri, mode);
        if (failed() || !opened) return;
        const jint number = env->CallIntMethod(opened, env->GetMethodID(fileType, "detachFd", "()I"));
        if (!failed()) file = number;
    }();
    std::string why = takeException(env);
    env->PopLocalFrame(nullptr);
    if (!why.empty()) return std::unexpected{std::move(why)};
    if (file < 0) return std::unexpected{std::string{"nothing gives this file"}};
    return ContentFile{file};
}

ContentFile::~ContentFile() {
    if (m_number >= 0) ::close(m_number);
}

std::ptrdiff_t ContentFile::read(std::span<std::byte> to) const {
    ssize_t got = 0;
    do {
        got = ::read(m_number, to.data(), to.size());
    } while (got < 0 && errno == EINTR);
    return got;
}

std::string ContentFile::writeAndClose(std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t count = ::write(m_number, bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return std::generic_category().message(count < 0 ? errno : EIO);
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
    // Closed whatever it returns.
    return ::close(std::exchange(m_number, -1)) == 0 ? std::string{} : std::generic_category().message(errno);
}
#endif

AddressedFile readFileAddress(const std::string& address, const std::optional<FileStamp>& known, std::size_t most,
                              const char* (*accept)(std::span<const std::byte>)) {
    AddressedFile file;
    if (isContentAddress(address)) {
#if defined(__ANDROID__)
        const auto source = ContentFile::open(address, ContentFile::Purpose::Read);
        if (!source) {
            file.outcome = Outcome::Refused;
            file.problem = std::format("it is gone, or this app may not read it ({})", source.error());
            return file;
        }
        file.stamp = stampOf(*source);
        readAll(*source, file, known, most, accept);
        return file;
#else
        return without(Outcome::Refused, "only Android has content:// addresses");
#endif
    }
    const std::optional<fs::path> path = filePath(address);
    if (!path) return without(Outcome::Refused, "a path that isn't valid UTF-8");
    std::error_code ec;
    const fs::file_type kind = fs::status(*path, ec).type();
    if (kind == fs::file_type::not_found) return without(Outcome::Missing, "");
    if (kind == fs::file_type::directory) return without(Outcome::Refused, "it is a folder");
    // Reading a device or a pipe may never end. (None: it couldn't be looked at, and can't be opened then.)
    if (kind != fs::file_type::regular && kind != fs::file_type::none)
        return without(Outcome::Refused, "it isn't a regular file");
    const auto time = fs::last_write_time(*path, ec);
    if (!ec)
        if (const std::uintmax_t size = fs::file_size(*path, ec); !ec)
            file.stamp = FileStamp{.time = static_cast<std::int64_t>(time.time_since_epoch().count()), .size = size};
    DiskSource source{std::ifstream{*path, std::ios::binary}};
    if (!source.in) return without(Outcome::Busy, "the file can't be opened");
    readAll(source, file, known, most, accept);
    return file;
}

} // namespace imlui::platform
