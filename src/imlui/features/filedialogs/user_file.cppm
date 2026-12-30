// Module wrapper around the files the user names (a file dialog's answer, a file dropped on the window): whole files
// read and written by a UTF-8 path, or on Android by the content:// URI its file picker gives, which only the system's
// ContentResolver opens (imlui.platform.file_address). The app's own files are the resources' (imlui.resources) and
// the storage's (imlui.storage).
//
// In a browser the paths are in a file system in memory, where the file dialogs put the files chosen
// (imlui.features.filedialogs.backends.gui). A file written is also downloaded (web/filedialogs.lib.js), whatever its
// path: in memory alone the user would never get it.
module;

#include <errno.h> // errno: a macro, not in `import std`

#if defined(__EMSCRIPTEN__)
#include <stddef.h> // size_t, before `import std`
extern "C" int imlui_web_save_file(const char* path, const char* data, size_t size); // web/filedialogs.lib.js
#endif

export module imlui.features.filedialogs.user_file;

import std;

import imlui.platform.atomic_file;
import imlui.platform.file_address;

export namespace imlui::platform {

/// What's wrong with `path` as a user's file, "" when nothing: it must be valid UTF-8 and absolute, or a content:// URI.
[[nodiscard]] std::string userPathProblem(std::string_view path);

/// The file's bytes, or why it can't be read. `path`: userPathProblem() finds nothing.
[[nodiscard]] std::expected<std::string, std::string> readUserFile(std::string_view path);

/// Makes `bytes` the file's contents (a new file, or instead of what it had): "", or why not. Replaced whole, through a
/// temporary file next to it, so a crash leaves the old contents or the new; written in place where that can't be (a
/// content:// URI, a folder the app may not add files to). A link's target is written, and the file keeps its
/// permission bits. In a browser: "" once the browser has the download, which it or the user may still refuse.
[[nodiscard]] std::string writeUserFile(std::string_view path, std::string_view bytes);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace fs = std::filesystem;

namespace {

/// `s` as a path; nullopt for bytes that aren't UTF-8.
std::optional<fs::path> pathFromUtf8(std::string_view s) {
    try {
        return fs::path{std::u8string{s.begin(), s.end()}};
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

/// What the stream that just failed ran into.
std::string lastError() { return errno != 0 ? std::generic_category().message(errno) : "the system gave no reason"; }

#if defined(__EMSCRIPTEN__)
/// Writes the file and downloads it; "" or why not.
std::string download(const fs::path& path, std::string_view bytes) {
    const int error = imlui_web_save_file(path.c_str(), bytes.data(), bytes.size());
    return error != 0 ? std::generic_category().message(error) : std::string{};
}
#else
/// A name for the temporary file next to `target`.
fs::path tempFor(const fs::path& target) {
    static std::mt19937_64 random{std::random_device{}()}; // main thread only
    fs::path name{"."};
    name += target.filename();
    name += std::format(".{:016x}.tmp", random());
    return target.parent_path() / name;
}

/// Whether the app may add files to the folder `temp` is in: tried with `temp`, which is gone again afterwards.
bool canCreate(const fs::path& temp) {
    const bool created = std::ofstream{temp, std::ios::binary}.is_open();
    std::error_code ec;
    if (created) fs::remove(temp, ec);
    return created;
}

/// Writes over the file in place; "" or why not.
std::string writeInPlace(const fs::path& path, std::string_view bytes) {
    errno = 0;
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    out.write(bytes.data(), std::ssize(bytes));
    out.close();
    return out ? std::string{} : lastError();
}
#endif

#if defined(__ANDROID__)
std::expected<std::string, std::string> readContent(const std::string& uri) {
    const auto file = ContentFile::open(uri, ContentFile::Purpose::Read);
    if (!file) return std::unexpected{file.error()};
    // Up to the end there is: a provider may give a pipe, which doesn't know its length.
    constexpr std::size_t chunk = std::size_t{256} * 1024;
    std::string bytes;
    try {
        for (std::ptrdiff_t got = 1; got > 0;) {
            const std::size_t had = bytes.size();
            bytes.resize_and_overwrite(had + chunk, [&](char* data, std::size_t) {
                got = file->read(std::as_writable_bytes(std::span{data + had, chunk}));
                return had + static_cast<std::size_t>(std::max<std::ptrdiff_t>(got, 0));
            });
            if (got < 0) return std::unexpected{lastError()};
        }
    } catch (const std::bad_alloc&) {
        return std::unexpected{std::string{"there isn't enough memory for it"}};
    }
    return bytes;
}

std::string writeContent(const std::string& uri, std::string_view bytes) {
    auto file = ContentFile::open(uri, ContentFile::Purpose::Write);
    return file ? file->writeAndClose(bytes) : file.error();
}
#endif

} // namespace

std::string userPathProblem(std::string_view path) {
    if (path.empty()) return "the path is empty";
    if (path.contains('\0')) return "the path has a zero byte";
#if defined(__ANDROID__)
    if (isContentAddress(path)) return {};
#endif
    const auto p = pathFromUtf8(path);
    if (!p) return "the path isn't valid UTF-8";
    if (!p->is_absolute())
        return std::format("'{}' isn't an absolute path (the app's own files: ui.resource, storage)", path);
    return {};
}

std::expected<std::string, std::string> readUserFile(std::string_view path) {
    const auto failed = [&](std::string_view why) {
        return std::unexpected{std::format("can't read '{}': {}", path, why)};
    };
#if defined(__ANDROID__)
    if (isContentAddress(path)) {
        auto bytes = readContent(std::string{path});
        if (!bytes) return failed(bytes.error());
        return bytes;
    }
#endif
    const std::optional<fs::path> file = pathFromUtf8(path);
    if (!file) return failed("not valid UTF-8");
    std::error_code ec;
    if (fs::is_directory(*file, ec)) return failed("it is a folder"); // Windows says only "permission denied"
    errno = 0;
    std::ifstream in{*file, std::ios::binary};
    if (!in) return failed(lastError());
    // In chunks, up to the end there is: a file may be longer or shorter than it said (a pipe, /proc).
    constexpr std::size_t chunk = std::size_t{256} * 1024;
    std::string bytes;
    try {
        // With room for the chunk that finds the end, which would else double a large file's memory.
        if (const std::uintmax_t size = fs::file_size(*file, ec); !ec && size < bytes.max_size() - chunk)
            bytes.reserve(static_cast<std::size_t>(size) + chunk);
        while (in) {
            const std::size_t had = bytes.size();
            bytes.resize_and_overwrite(had + chunk, [&](char* data, std::size_t) {
                in.read(data + had, static_cast<std::streamsize>(chunk));
                return had + static_cast<std::size_t>(in.gcount());
            });
        }
    } catch (const std::bad_alloc&) {
        return failed("there isn't enough memory for it");
    }
    if (in.bad()) return failed(lastError());
    return bytes;
}

std::string writeUserFile(std::string_view path, std::string_view bytes) {
    const auto failed = [&](std::string_view why) {
        return why.empty() ? std::string{} : std::format("can't write '{}': {}", path, why);
    };
#if defined(__ANDROID__)
    if (isContentAddress(path)) return failed(writeContent(std::string{path}, bytes));
#endif
    std::optional<fs::path> target = pathFromUtf8(path);
    if (!target) return failed("not valid UTF-8");
    std::error_code ec;
    if (fs::is_directory(*target, ec)) return failed("it is a folder");
#if defined(__EMSCRIPTEN__)
    return failed(download(*target, bytes));
#else
    if (fs::path real = fs::canonical(*target, ec); !ec) target = std::move(real); // a link stays one
    const fs::file_status before = fs::status(*target, ec);
    const bool existed = !ec && fs::exists(before);
    if (existed) {
        // One the app may not write stays, though its folder may let it be replaced.
        const auto opens = [&] {
            errno = 0;
            return std::fstream{*target, std::ios::binary | std::ios::in | std::ios::out}.is_open();
        };
        if (!retryWhileHeld(*target, opens)) return failed(lastError());
    }
    // In place only where the folder takes no new file, or there are no contents to keep (a device, a pipe): writing in
    // place empties the file first, which a full disk would leave so.
    if (const fs::path temp = tempFor(*target); (!existed || fs::is_regular_file(before)) && canCreate(temp)) {
        return replaceFileAtomically(*target, temp, bytes);
    }
    return failed(writeInPlace(*target, bytes));
#endif
}

} // namespace imlui::platform
