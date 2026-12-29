// Module wrapper around the OS calls that replace a file atomically and durably: the bytes go to a temporary file,
// which is flushed to the disk and then renamed over the target, so a crash or a power cut leaves either the old file
// or the new one, never a part of either. Windows and POSIX APIs only in this file.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <errno.h>    // errno, EINTR: macros, not in `import std`
#include <fcntl.h>    // open, O_* flags, fcntl (F_FULLFSYNC on Apple)
#include <sys/stat.h> // stat, fchmod
#include <unistd.h>   // write, fsync, close
#endif

export module imlui.platform.atomic_file;

import std;

export namespace imlui::platform {

/// Writes `bytes` to `temp` (created: it must not exist), flushes it to the disk, and renames it over `target` (which
/// it replaces, when it exists). `temp` must be in `target`'s folder: a rename is atomic only within one file system.
/// Returns "" when done, else what failed (and `temp` is removed). Readers see the old `target` or the new one, never a
/// part of it, however the process or the machine stops. On POSIX an existing `target` keeps its permissions, and
/// `temp` is never open to more users than it is; a new one gets the usual permissions (the umask's). A `target`
/// another program holds open is waited for as retryWhileHeld() does.
[[nodiscard]] std::string replaceFileAtomically(const std::filesystem::path& target, const std::filesystem::path& temp,
                                                std::string_view bytes);

/// Waits until what was written to `file`, which nobody has open to write any more, is on the disk: "" or why not. For
/// one written in pieces, before it is renamed or what it was made from is removed.
[[nodiscard]] std::string flushToDisk(const std::filesystem::path& file);

/// Calls `attempt`, which opens or replaces `file`, until it returns true: on Windows again for about 150 ms in all (it
/// is the main thread that waits), as a virus scanner, an indexer or another instance of the app may hold the file (or
/// the new one it is replaced with) for a moment, which keeps others from writing or replacing it. A folder or a
/// read-only file fails at once, and elsewhere nothing is tried twice: an open file keeps nobody from it there. Returns
/// whether `attempt` did.
[[nodiscard]] bool retryWhileHeld(const std::filesystem::path& file, const std::function<bool()>& attempt);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace fs = std::filesystem;

namespace {

/// `p` in UTF-8 for a message (a name the OS allows but UTF-8 can't spell shows as "?").
std::string shown(const fs::path& p) {
    try {
        const std::u8string s = p.u8string();
        return std::string{s.begin(), s.end()};
    } catch (const std::exception&) {
        return "?";
    }
}

#if defined(_WIN32)
std::string failure(std::string_view what, const fs::path& p, DWORD code) {
    return std::format("{} '{}': {}", what, shown(p), std::system_category().message(static_cast<int>(code)));
}
#else
std::string failure(std::string_view what, const fs::path& p, int code) {
    return std::format("{} '{}': {}", what, shown(p), std::generic_category().message(code));
}
#endif

#if !defined(_WIN32)
/// On Apple fsync leaves the data in the drive's cache; F_FULLFSYNC flushes that too.
bool synced(int fd) {
#if defined(F_FULLFSYNC)
    if (::fcntl(fd, F_FULLFSYNC) == 0) return true;
#endif
    return ::fsync(fd) == 0;
}
#endif

} // namespace

std::string flushToDisk(const fs::path& file) {
#if defined(_WIN32)
    HANDLE handle = INVALID_HANDLE_VALUE;
    DWORD code = ERROR_SUCCESS;
    const auto opens = [&] {
        handle = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        code = GetLastError();
        return handle != INVALID_HANDLE_VALUE;
    };
    if (!retryWhileHeld(file, opens)) return failure("can't open", file, code);
    const bool flushed = FlushFileBuffers(handle);
    code = GetLastError();
    CloseHandle(handle);
    return flushed ? std::string{} : failure("can't flush", file, code);
#else
    const int fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return failure("can't open", file, errno);
    const int code = synced(fd) ? 0 : errno;
    ::close(fd);
    return code == 0 ? std::string{} : failure("can't flush", file, code);
#endif
}

bool retryWhileHeld([[maybe_unused]] const fs::path& file, const std::function<bool()>& attempt) {
    if (attempt()) return true;
#if defined(_WIN32)
    // Which error tells a held file from one the user may not write isn't certain (a replace gives "access is denied"
    // for both), so any failure is tried again, unless the file's attributes explain it.
    const DWORD attributes = GetFileAttributesW(file.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY)))
        return false;
    for (const DWORD milliseconds : {10u, 20u, 40u, 80u}) {
        Sleep(milliseconds);
        if (attempt()) return true;
    }
#endif
    return false;
}

std::string replaceFileAtomically(const fs::path& target, const fs::path& temp, std::string_view bytes) {
#if defined(_WIN32)
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return failure("can't create", temp, GetLastError());
    std::string error;
    for (std::size_t done = 0; done < bytes.size() && error.empty();) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - done, std::size_t{1} << 30));
        DWORD written = 0;
        if (!WriteFile(file, bytes.data() + done, chunk, &written, nullptr) || written == 0)
            error = failure("can't write", temp, GetLastError());
        done += written;
    }
    // To the disk before the rename: otherwise a power cut could leave the renamed file empty.
    if (error.empty() && !FlushFileBuffers(file)) error = failure("can't flush", temp, GetLastError());
    CloseHandle(file);
    // MOVEFILE_WRITE_THROUGH: returns once the rename is on the disk too.
    DWORD code = ERROR_SUCCESS;
    const auto move = [&] {
        if (MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        code = GetLastError();
        return false;
    };
    if (error.empty() && !retryWhileHeld(target, move)) error = failure("can't replace", target, code);
    if (!error.empty()) DeleteFileW(temp.c_str());
    return error;
#else
    struct ::stat old{};
    const bool replaces = ::stat(target.c_str(), &old) == 0;
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, replaces ? 0600 : 0666);
    if (fd < 0) return failure("can't create", temp, errno);
    std::string error;
    for (std::size_t done = 0; done < bytes.size() && error.empty();) {
        const ::ssize_t n = ::write(fd, bytes.data() + done, std::min<std::size_t>(bytes.size() - done, 1u << 30));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0)
            error = failure("can't write", temp, n < 0 ? errno : EIO);
        else
            done += static_cast<std::size_t>(n);
    }
    // Where it can't be (a file system without permissions), all its files have the same.
    if (replaces) static_cast<void>(::fchmod(fd, old.st_mode & 07777));
    // To the disk before the rename.
    if (error.empty() && !synced(fd)) error = failure("can't flush", temp, errno);
    if (::close(fd) != 0 && error.empty()) error = failure("can't write", temp, errno);
    if (error.empty() && std::rename(temp.c_str(), target.c_str()) != 0)
        error = failure("can't replace", target, errno);
    if (!error.empty()) {
        std::error_code ec;
        fs::remove(temp, ec);
        return error;
    }
    // The rename itself is durable once the folder is flushed. A failure here leaves the new file in place, readable
    // now, at worst the old one after a power cut: not reported.
    fs::path folder = target.parent_path();
    if (folder.empty()) folder = ".";
    if (const int dir = ::open(folder.c_str(), O_RDONLY | O_CLOEXEC); dir >= 0) {
        ::fsync(dir);
        ::close(dir);
    }
    return {};
#endif
}

} // namespace imlui::platform
