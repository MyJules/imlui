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

/// A file read by readFileAddress().
struct AddressedFile {
    std::optional<FileStamp> stamp; ///< taken before the bytes; nullopt when the system doesn't tell
    bool unchanged = false;         ///< the stamp is `known`: nothing was read
    std::vector<std::byte> bytes{};
};

/// Why a file wasn't read.
struct FileProblem {
    bool missing = false;   ///< there is none at the address
    bool mayPass = false;   ///< it is there but couldn't be read now (no permission, held by another program)
    std::string message{};
};

/// Reads the whole file at `address` (isFileAddress()). Any thread. `known`: the stamp of an earlier read, whose file
/// isn't read again. `accept` sees the first bytes (64, or the whole of a smaller file) and says why they aren't what
/// is wanted, "" when they are: of another file, however large, only these are read. A file of more than `most` bytes
/// is refused, and so is what isn't a regular file (a folder, a device).
[[nodiscard]] std::expected<AddressedFile, FileProblem>
readFileAddress(const std::string& address, const std::optional<FileStamp>& known, std::size_t most,
                std::string (*accept)(std::span<const std::byte> start));

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t startBytes = 64;

/// An open file: `read(to)` gives how many bytes it read, 0 at the end; nullopt when it can't be read on.
using Reader = std::function<std::optional<std::size_t>(std::span<std::byte>)>;

std::expected<AddressedFile, FileProblem> readAll(const Reader& read, std::optional<FileStamp> stamp,
                                                  const std::optional<FileStamp>& known, std::size_t most,
                                                  std::string (*accept)(std::span<const std::byte>)) {
    AddressedFile file{.stamp = stamp};
    if (stamp && stamp == known) {
        file.unchanged = true;
        return file;
    }
    const auto tooLarge = [&] {
        return std::unexpected{FileProblem{.message = std::format("the file is larger than {} MiB", most >> 20)}};
    };
    std::size_t had = 0;
    // Fills the buffer as far as the file goes; false when it can't be read on.
    const auto fill = [&] {
        while (had < file.bytes.size()) {
            const std::optional<std::size_t> got = read(std::span{file.bytes}.subspan(had));
            if (!got) return false;
            if (*got == 0) break;
            had += *got;
        }
        return true;
    };
    const auto cut = std::unexpected{FileProblem{.mayPass = true, .message = "the file can't be read"}};
    file.bytes.resize(startBytes);
    if (!fill()) return cut;
    if (std::string wrong = accept(std::span{file.bytes}.first(had)); !wrong.empty())
        return std::unexpected{FileProblem{.message = std::move(wrong)}};
    if (stamp && stamp->size > most) return tooLarge();
    // A byte more than there should be finds the end; a file that grew, or didn't say its size, goes on.
    std::size_t next = stamp ? static_cast<std::size_t>(stamp->size) + 1 : std::size_t{1} << 20;
    while (had == file.bytes.size()) {
        if (had > most) return tooLarge();
        file.bytes.resize(std::max(next, had + 1));
        next = file.bytes.size() * 2;
        if (!fill()) return cut;
    }
    file.bytes.resize(had);
    return file;
}

#if defined(__ANDROID__)
std::expected<AddressedFile, FileProblem> readContent(const std::string& address, const std::optional<FileStamp>& known,
                                                      std::size_t most,
                                                      std::string (*accept)(std::span<const std::byte>)) {
    const std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> in{SDL_IOFromFile(address.c_str(), "rb"), &SDL_CloseIO};
    if (!in) return std::unexpected{FileProblem{.message = SDL_GetError()}};
    std::optional<FileStamp> stamp;
    const auto fd = static_cast<int>(SDL_GetNumberProperty(SDL_GetIOProperties(in.get()),
                                                           SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1));
    // A provider may give a pipe, which has neither.
    if (struct stat s{}; fd >= 0 && fstat(fd, &s) == 0 && S_ISREG(s.st_mode))
        stamp = FileStamp{.time = std::int64_t{s.st_mtim.tv_sec} * 1'000'000'000 + s.st_mtim.tv_nsec,
                          .size = static_cast<std::uint64_t>(s.st_size)};
    return readAll(
        [&](std::span<std::byte> to) -> std::optional<std::size_t> {
            const std::size_t got = SDL_ReadIO(in.get(), to.data(), to.size());
            if (got == 0 && SDL_GetIOStatus(in.get()) == SDL_IO_STATUS_ERROR) return std::nullopt;
            return got;
        },
        stamp, known, most, accept);
}
#endif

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

std::expected<AddressedFile, FileProblem> readFileAddress(const std::string& address,
                                                          const std::optional<FileStamp>& known, std::size_t most,
                                                          std::string (*accept)(std::span<const std::byte>)) {
    if (isContentAddress(address)) {
#if defined(__ANDROID__)
        return readContent(address, known, most, accept);
#else
        return std::unexpected{FileProblem{.message = "only Android has content:// addresses"}};
#endif
    }
    const std::optional<fs::path> path = filePath(address);
    if (!path) return std::unexpected{FileProblem{.message = "a path that isn't valid UTF-8"}};
    std::error_code ec;
    const fs::file_type kind = fs::status(*path, ec).type();
    if (kind == fs::file_type::not_found) return std::unexpected{FileProblem{.missing = true}};
    if (kind == fs::file_type::directory) return std::unexpected{FileProblem{.message = "it is a folder"}};
    // Reading a device or a pipe may never end.
    if (kind != fs::file_type::regular && kind != fs::file_type::none && kind != fs::file_type::unknown)
        return std::unexpected{FileProblem{.message = "it isn't a regular file"}};
    std::optional<FileStamp> stamp;
    const auto time = fs::last_write_time(*path, ec);
    if (!ec)
        if (const std::uintmax_t size = fs::file_size(*path, ec); !ec)
            stamp = FileStamp{.time = static_cast<std::int64_t>(time.time_since_epoch().count()), .size = size};
    std::ifstream in{*path, std::ios::binary};
    if (!in) return std::unexpected{FileProblem{.mayPass = true, .message = "the file can't be opened"}};
    return readAll(
        [&](std::span<std::byte> to) -> std::optional<std::size_t> {
            in.read(reinterpret_cast<char*>(to.data()), static_cast<std::streamsize>(to.size()));
            if (in.bad()) return std::nullopt;
            return static_cast<std::size_t>(in.gcount());
        },
        stamp, known, most, accept);
}

} // namespace imlui::platform
