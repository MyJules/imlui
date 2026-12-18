// Module wrapper around the C runtime and OS calls imlui.log writes through: stderr and whether it shows color, a log
// file opened for appending by any name, the local time, and the system's own log on Android (logcat) and in a browser
// (its console). The Windows, POSIX, Android and Emscripten headers the logger needs only in this file.
module;

#include <errno.h> // errno: a macro, not in `import std`
#include <stdio.h> // stderr (a macro), _fileno / fileno, _wfsopen: not in `import std`
#include <time.h>  // localtime_s / localtime_r: not in `import std`
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <io.h>      // _get_osfhandle
#include <share.h>   // _SH_DENYNO
#include <windows.h> // GetConsoleMode, SetConsoleMode
#else
#include <unistd.h> // isatty
#endif
#if defined(__ANDROID__)
#include <android/log.h> // __android_log_write (liblog, linked by src/CMakeLists.txt)
#elif defined(__EMSCRIPTEN__)
#include <emscripten/console.h>
#endif

export module imlui.platform.log_output;

import std;

export namespace imlui::platform {

/// How loud a line for the system's log is: Android's priorities (verbose to fatal), a browser console's methods (log,
/// warn, error). In the order of imlui::log::Level.
enum class SystemLogLevel { Trace, Debug, Info, Warn, Error, Critical };

/// The C runtime's stderr (`import std` exports no `stderr`).
[[nodiscard]] std::FILE* standardError();

/// Whether text written to stderr now shows ANSI colors: a terminal. On Windows a console, whose virtual terminal
/// processing this turns on when it is off (asked on every call, so a mode another part of the program restored is
/// seen); false when the console can't (before Windows 10). Elsewhere a terminal (asked on every call too) whose TERM is
/// one known for color, or with COLORTERM set (spdlog's rule; the environment read once). False for a file or a pipe.
[[nodiscard]] bool stderrTakesColor();

/// Opens `path` to append bytes as they are (binary), by its UTF-16 name on Windows (any file name, not only the ANSI
/// code page's). Or why it can't be opened.
[[nodiscard]] std::expected<std::FILE*, std::string> openToAppend(const std::filesystem::path& path);

/// `t` in local time (thread-safe, unlike std::localtime).
[[nodiscard]] std::tm localTime(std::time_t t);

/// Writes `text` to the system's log: on Android logcat, under `tag`, at `level`'s priority; in a browser its console
/// (`console.log`, `warn` or `error` by `level`), as `[tag] text`. Nothing elsewhere.
void writeSystemLog(SystemLogLevel level, const char* tag, const char* text);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

std::FILE* standardError() { return stderr; }

bool stderrTakesColor() {
#if defined(_WIN32)
    // A window program's stderr has no descriptor (-2), and _get_osfhandle would call the invalid parameter handler.
    const int fd = _fileno(stderr);
    if (fd < 0) return false;
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
    DWORD mode = 0;
    if (handle == INVALID_HANDLE_VALUE || handle == nullptr || !GetConsoleMode(handle, &mode)) return false;
    return (mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0 ||
           SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#elif defined(__ANDROID__) || defined(__EMSCRIPTEN__)
    return false;
#else
    // Whether stderr is a terminal is asked on every call, as on Windows: a program may point stderr elsewhere after
    // its first line (a test's CaptureStderr does). The environment is read once.
    if (!isatty(fileno(stderr))) return false;
    static const bool color = [] {
        if (std::getenv("COLORTERM")) return true;
        const char* term = std::getenv("TERM");
        if (!term) return false;
        const std::string_view name{term};
        constexpr std::array<std::string_view, 16> known{"ansi",  "color", "console",   "cygwin", "gnome", "konsole",
                                                         "kterm", "linux", "msys",      "putty",  "rxvt",  "screen",
                                                         "vt100", "xterm", "alacritty", "vt102"};
        return std::ranges::any_of(known, [&](std::string_view k) { return name.contains(k); });
    }();
    return color;
#endif
}

std::expected<std::FILE*, std::string> openToAppend(const std::filesystem::path& path) {
#if defined(_WIN32)
    // _wfsopen: _wfopen with the sharing said (others may read and write the log meanwhile), and not deprecated.
    std::FILE* file = _wfsopen(path.c_str(), L"ab", _SH_DENYNO);
#else
    std::FILE* file = std::fopen(path.c_str(), "ab");
#endif
    if (!file) return std::unexpected{std::generic_category().message(errno)};
    return file;
}

std::tm localTime(std::time_t t) {
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    return local;
}

void writeSystemLog([[maybe_unused]] SystemLogLevel level, [[maybe_unused]] const char* tag,
                    [[maybe_unused]] const char* text) {
#if defined(__ANDROID__)
    constexpr std::array<int, 6> priorities{ANDROID_LOG_VERBOSE, ANDROID_LOG_DEBUG, ANDROID_LOG_INFO,
                                            ANDROID_LOG_WARN,    ANDROID_LOG_ERROR, ANDROID_LOG_FATAL};
    __android_log_write(priorities[static_cast<std::size_t>(level)], tag, text);
#elif defined(__EMSCRIPTEN__)
    const std::string line = std::format("[{}] {}", tag, text);
    if (level >= SystemLogLevel::Error)
        emscripten_console_error(line.c_str());
    else if (level == SystemLogLevel::Warn)
        emscripten_console_warn(line.c_str());
    else
        emscripten_console_log(line.c_str());
#endif
}

} // namespace imlui::platform
