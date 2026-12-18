// imlui's logger: lines with the time, the name and the level, to stderr (colored by level on a terminal) or, on
// Android and in a browser, to the system's log; and to any log files (addFileSink).
//
//   import imlui.log;
//   imlui::log::info("loaded {} in {} ms", path, ms);
//
// Formatting uses std::format on the caller side; the logger only receives the finished string. The templates check
// enabled() first: a message at a level that is off is never formatted (its arguments' formatters don't run).
//
// Small on purpose: one fixed line format (no pattern language), no registry, and its outputs a closed set (stderr or
// the queue that holds its lines, the system's log, the files). The OS calls are imlui.platform.log_output's.
export module imlui.log;

import std;

import imlui.platform.leak_report;
import imlui.platform.log_output;

export namespace imlui::log {

enum class Level { Trace, Debug, Info, Warn, Error, Critical };

/// Also log into file `path`, appending (any file name: on Windows it's opened by its UTF-16 name, so characters
/// outside the ANSI code page work). Safe while other threads log. False, with the reason logged, when the file
/// can't be opened.
bool addFileSink(const std::filesystem::path& path);

void setLevel(Level level);

/// Whether a message at `level` is logged: one atomic load, no lock. Check it before building a message that costs
/// something; the templates below do.
[[nodiscard]] bool enabled(Level level);

/// Logs an already formatted message; `source` tags it, e.g. "lua". Does nothing when `level` isn't enabled().
void write(Level level, std::string_view msg, std::string_view source = {});

/// Writes out what the log files buffer: before the process may be killed (an app sent to the background on a
/// phone). Warnings and errors are flushed as they are logged.
void flush();

/// While held, messages for stderr wait (the last 1000) and are written out when it ends: a terminal app's screen is
/// its own, and a line over it would break its picture. A log file (addFileSink) gets them at once as always.
void holdConsole(bool hold);

template <class... A> void trace(std::format_string<A...> f, A&&... a) {
    if (enabled(Level::Trace)) write(Level::Trace, std::format(f, std::forward<A>(a)...));
}
template <class... A> void debug(std::format_string<A...> f, A&&... a) {
    if (enabled(Level::Debug)) write(Level::Debug, std::format(f, std::forward<A>(a)...));
}
template <class... A> void info(std::format_string<A...> f, A&&... a) {
    if (enabled(Level::Info)) write(Level::Info, std::format(f, std::forward<A>(a)...));
}
template <class... A> void warn(std::format_string<A...> f, A&&... a) {
    if (enabled(Level::Warn)) write(Level::Warn, std::format(f, std::forward<A>(a)...));
}
template <class... A> void error(std::format_string<A...> f, A&&... a) {
    if (enabled(Level::Error)) write(Level::Error, std::format(f, std::forward<A>(a)...));
}
template <class... A> void critical(std::format_string<A...> f, A&&... a) {
    if (enabled(Level::Critical)) write(Level::Critical, std::format(f, std::forward<A>(a)...));
}

} // namespace imlui::log

module :private;

namespace imlui::log {

namespace {

// What spdlog, which imlui used before, wrote: tools and people that read imlui's logs keep working.
constexpr std::array<std::string_view, 6> logLevelNames{"trace", "debug", "info", "warning", "error", "critical"};
#if defined(_WIN32)
constexpr std::string_view logFileLineEnd = "\r\n"; // stderr is in text mode: its '\n' becomes "\r\n" too
#else
constexpr std::string_view logFileLineEnd = "\n";
#endif

/// A line for stderr waiting while it is held: without color, which is decided when it is written.
struct HeldLogLine {
    Level level = Level::Info;
    std::string text;           ///< "[HH:MM:SS.mmm] [imlui] [level] msg"
    std::size_t prefixSize = 0; ///< up to the level's "]": the colored part
};

/// What the logger keeps besides its level. Never deleted: errors reported from Lua finalizers during static
/// destruction still log. The lines' outputs are all behind one mutex, so lines from several threads never interleave
/// and a file sink can be added while other threads log.
struct LogSinks {
    std::mutex mutex;
    std::vector<std::FILE*> files; ///< addFileSink's, open until the process ends
    std::deque<HeldLogLine> held;  ///< stderr's lines while held (holdConsole), the last logHeldLimit
    bool holding = false;
};

/// The level: constant-initialized and trivially destroyed, so enabled() is one atomic load, at any time.
constinit std::atomic<Level> logLevel{Level::Debug};

LogSinks& logSinks() {
    // Allocated under a LeakIgnoreScope (and so are the files addFileSink adds), so the exit leak report of a debug
    // build leaves it out.
    static LogSinks* const sinks = [] {
        const platform::LeakIgnoreScope ignore;
        return new LogSinks; // never deleted, see above
    }();
    return *sinks;
}

void writeBytes(std::FILE* file, std::string_view bytes) { std::fwrite(bytes.data(), 1, bytes.size(), file); }

// An Android app's stderr goes nowhere: its log is logcat's (`adb logcat -s imlui`), which stamps every line with the
// time, the level and the tag itself. A browser shows stderr's lines all as errors; its console takes each line at
// its level. So there the system's log takes stderr's place (the `#if`s below).
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
constexpr std::array<std::string_view, 6> logLevelColors{"\033[37m",        "\033[36m",        "\033[32m",
                                                         "\033[33m\033[1m", "\033[31m\033[1m", "\033[1m\033[41m"};
constexpr std::string_view logColorEnd = "\033[m";
constexpr std::size_t logHeldLimit = 1000;
/// "[YYYY-MM-DD ": what a log file's line has before stderr's.
constexpr std::size_t logDateSize = 12;

/// Writes a line to stderr, its time, name and level colored when stderr shows color. Under the sinks' mutex.
void writeStderrLine(Level level, std::string_view text, std::size_t prefixSize) {
    std::string line;
    if (platform::stderrTakesColor()) {
        line.reserve(text.size() + 16);
        line.append(logLevelColors[static_cast<std::size_t>(level)])
            .append(text.substr(0, prefixSize))
            .append(logColorEnd)
            .append(text.substr(prefixSize));
    } else {
        line.reserve(text.size() + 1);
        line.append(text);
    }
    line += '\n';
    writeBytes(platform::standardError(), line);
}
#endif

} // namespace

bool addFileSink(const std::filesystem::path& path) {
    try {
        std::expected<std::FILE*, std::string> file;
        {
            const platform::LeakIgnoreScope ignore; // the file is kept open until the process ends
            file = platform::openToAppend(path);
        }
        if (!file) {
            const std::u8string name = path.generic_u8string();
            write(Level::Error,
                  std::format("can't open log file '{}': {}", std::string{name.begin(), name.end()}, file.error()));
            return false;
        }
        LogSinks& sinks = logSinks();
        const platform::LeakIgnoreScope ignore; // the list's growth
        const std::scoped_lock lock{sinks.mutex};
        try {
            sinks.files.push_back(*file);
        } catch (...) {
            std::fclose(*file);
            throw;
        }
    } catch (const std::exception& e) { // out of memory
        write(Level::Error, std::string{"can't add a log file: "} + e.what());
        return false;
    }
    return true;
}

void setLevel(Level level) { logLevel.store(level, std::memory_order_relaxed); }

bool enabled(Level level) { return level >= logLevel.load(std::memory_order_relaxed); }

void write(Level level, std::string_view msg, std::string_view source) {
    if (!enabled(level)) return; // before the line is built
    try {
        const auto now = std::chrono::system_clock::now();
        const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
        const auto millis =
            std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
        const std::tm t = platform::localTime(seconds);
        // The file's line; stderr's is it without the date, the system log's the message alone ("[source] msg").
        std::string line;
        line.reserve(64 + source.size() + msg.size());
        std::format_to(std::back_inserter(line), "[{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}] [imlui] [{}]",
                       t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, millis,
                       logLevelNames[static_cast<std::size_t>(level)]);
        const std::size_t prefixEnd = line.size();
        line += ' ';
        if (!source.empty()) line.append("[").append(source).append("] ");
        line.append(msg);

        LogSinks& sinks = logSinks();
        const std::scoped_lock lock{sinks.mutex};
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        {
            std::string text{"["}; // the line without its date: "[HH:MM:SS.mmm] ..."
            text.append(line, logDateSize);
            const std::size_t prefixSize = prefixEnd - logDateSize + 1;
            if (sinks.holding) {
                if (sinks.held.size() == logHeldLimit) sinks.held.pop_front();
                sinks.held.push_back({level, std::move(text), prefixSize});
            } else {
                writeStderrLine(level, text, prefixSize);
            }
        }
#else
        platform::writeSystemLog(static_cast<platform::SystemLogLevel>(level), "imlui", line.c_str() + prefixEnd + 1);
#endif
        for (std::FILE* file : sinks.files) {
            writeBytes(file, line);
            writeBytes(file, logFileLineEnd);
            if (level >= Level::Warn) std::fflush(file);
        }
    } catch (const std::exception&) { // out of memory: the line is lost, the caller goes on
    }
}

void flush() {
    LogSinks& sinks = logSinks();
    const std::scoped_lock lock{sinks.mutex};
    for (std::FILE* file : sinks.files)
        std::fflush(file);
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    std::fflush(platform::standardError());
#endif
}

void holdConsole([[maybe_unused]] bool hold) {
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    LogSinks& sinks = logSinks();
    const std::scoped_lock lock{sinks.mutex};
    sinks.holding = hold;
    if (hold) return;
    for (const HeldLogLine& line : sinks.held)
        writeStderrLine(line.level, line.text, line.prefixSize);
    // Emptied in place, its memory given back: a new queue's allocation would be reported as a leak (the sinks are
    // never freed).
    sinks.held.clear();
    sinks.held.shrink_to_fit();
    std::fflush(platform::standardError());
#endif
}

} // namespace imlui::log
