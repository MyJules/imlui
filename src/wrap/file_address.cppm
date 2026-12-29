// The files an app names by an address of the user's instead of a resource name: a full path, or on Android the
// content:// address its file picker and its gallery give, which only the system's ContentResolver opens (through SDL,
// used there alone). What tells such an address from a resource name is decided here, for Image, Video, AudioPlayer and
// playSound alike. In a browser a full path is one of the page's file system in memory, where a picked file lies.
module;

#if defined(__ANDROID__)
#include <SDL3/SDL.h>
#include <sys/stat.h>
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
struct ContentSource {
    std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> in;

    std::ptrdiff_t read(std::span<std::byte> to) {
        const std::size_t got = SDL_ReadIO(in.get(), to.data(), to.size());
        if (got == 0 && SDL_GetIOStatus(in.get()) == SDL_IO_STATUS_ERROR) return -1;
        return static_cast<std::ptrdiff_t>(got);
    }
};

/// A provider may give a pipe, which has neither.
std::optional<FileStamp> stampOf(SDL_IOStream* in) {
    const auto fd =
        static_cast<int>(SDL_GetNumberProperty(SDL_GetIOProperties(in), SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1));
    struct stat s{};
    if (fd < 0 || fstat(fd, &s) != 0 || !S_ISREG(s.st_mode)) return std::nullopt;
    return FileStamp{.time = std::int64_t{s.st_mtim.tv_sec} * 1'000'000'000 + s.st_mtim.tv_nsec,
                     .size = static_cast<std::uint64_t>(s.st_size)};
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

AddressedFile readFileAddress(const std::string& address, const std::optional<FileStamp>& known, std::size_t most,
                              const char* (*accept)(std::span<const std::byte>)) {
    AddressedFile file;
    if (isContentAddress(address)) {
#if defined(__ANDROID__)
        ContentSource source{{SDL_IOFromFile(address.c_str(), "rb"), &SDL_CloseIO}};
        // SDL doesn't pass on what Java threw.
        if (!source.in) return without(Outcome::Refused, "it is gone, or this app may not read it");
        file.stamp = stampOf(source.in.get());
        readAll(source, file, known, most, accept);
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
