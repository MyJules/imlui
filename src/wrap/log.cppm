// Module wrapper around spdlog.
//
//   import imlui.log;
//   imlui::log::info("loaded {} in {} ms", path, ms);
//
// Formatting uses std::format on the caller side; spdlog only receives the
// finished string, so no spdlog/fmt templates cross the module boundary.
// The templates check enabled() first: a message at a level that is off is
// never formatted (its arguments' formatters don't run).
module;

#include <stdlib.h> // malloc, free: spdlog's bundled fmt uses them without including it

#include <spdlog/spdlog.h>
#include <spdlog/sinks/base_sink.h>
#if defined(__ANDROID__)
#include <spdlog/sinks/android_sink.h> // logcat (liblog, linked by external/CMakeLists.txt)
#elif defined(__EMSCRIPTEN__)
#include <emscripten/console.h>
#else
#include <spdlog/sinks/stdout_color_sinks.h>
#endif

export module imlui.log;

import std;

import imlui.platform.leak_report;

export namespace imlui::log {

enum class Level { Trace, Debug, Info, Warn, Error, Critical };

/// Also log into file `path`, appending (any file name: on Windows it's opened by its UTF-16 name, so characters
/// outside the ANSI code page work). Safe while other threads log. False, with the reason logged, when the file
/// can't be opened.
bool addFileSink(const std::filesystem::path& path);

void setLevel(Level level);

/// Whether a message at `level` is logged (spdlog's should_log on the current logger): one atomic load, no lock.
/// Check it before building a message that costs something; the templates below do.
[[nodiscard]] bool enabled(Level level);

/// Logs an already formatted message; `source` tags it, e.g. "lua". Does nothing when `level` isn't enabled().
void write(Level level, std::string_view msg, std::string_view source = {});

/// Writes out what the sinks hold (a log file's buffer): before the process may be killed (an app sent to the
/// background on a phone). Warnings and errors are flushed as they are logged.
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

#if defined(__EMSCRIPTEN__)
/// The browser's console, each message at its level (stderr's lines are all errors there).
class ConsoleSink final : public spdlog::sinks::base_sink<std::mutex> {
protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        spdlog::memory_buf_t formatted;
        formatter_->format(msg, formatted);
        std::string text{formatted.data(), formatted.size()};
        if (text.ends_with('\n')) text.pop_back(); // the formatter's: each message is an entry of its own
        if (msg.level >= spdlog::level::err) emscripten_console_error(text.c_str());
        else if (msg.level == spdlog::level::warn) emscripten_console_warn(text.c_str());
        else emscripten_console_log(text.c_str());
    }
    void flush_() override {}
};
#endif

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
/// stderr, or while held (holdConsole) a queue for it.
class StderrSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    void hold(bool on) {
        const std::scoped_lock lock{mutex_};
        m_held = on;
        if (on) return;
        for (const spdlog::details::log_msg_buffer& msg : m_waiting)
            m_stderr.log(msg);
        m_waiting.clear(); // in place: a new queue's allocation would be reported as a leak, the sink is never freed
        m_stderr.flush();
    }

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        if (!m_held) {
            m_stderr.log(msg);
            return;
        }
        if (m_waiting.size() == 1000) m_waiting.pop_front();
        m_waiting.emplace_back(msg);
    }
    void flush_() override { m_stderr.flush(); }
    void set_pattern_(const std::string& pattern) override { m_stderr.set_pattern(pattern); }
    void set_formatter_(std::unique_ptr<spdlog::formatter> formatter) override {
        m_stderr.set_formatter(std::move(formatter));
    }

private:
    spdlog::sinks::stderr_color_sink_mt m_stderr;
    std::deque<spdlog::details::log_msg_buffer> m_waiting;
    bool m_held = false;
};

/// The one the loggers share (loggers()).
StderrSink* stderrSink = nullptr;
#endif

std::mutex loggerMutex; ///< serializes the changes of the logger (addFileSink, setLevel); writers don't take it

/// Every logger that was ever current, the current one last. Adding a sink replaces the logger with a copy that has
/// the sink (a logger's sink list mustn't change while other threads log through it). The replaced one is kept, not
/// freed: a writer that loaded the pointer just before the swap may still be logging through it. That holds nothing
/// open the current one doesn't (the copy shares its sinks), and only addFileSink adds one, a handful per process.
/// So writers need no lock and no reference count: one atomic load (current()), on every message, enabled or not.
std::vector<std::shared_ptr<spdlog::logger>>& loggers() {
    // Never deleted: errors reported from Lua finalizers during static destruction still log through it. Allocated
    // under a LeakIgnoreScope (the loggers, their sinks, the list; addFileSink's too), so the exit leak report of a
    // debug build leaves them out.
    static auto* const all = [] {
        const platform::LeakIgnoreScope ignore;
#if defined(__ANDROID__)
        // An Android app's stderr goes nowhere: its log is logcat's (`adb logcat -s imlui`), which stamps every line
        // with the time, the level and the tag itself.
        auto sink = std::make_shared<spdlog::sinks::android_sink_mt>("imlui");
        auto lg = std::make_shared<spdlog::logger>("imlui", sink);
        lg->set_pattern("%v");
#elif defined(__EMSCRIPTEN__)
        auto lg = std::make_shared<spdlog::logger>("imlui", std::make_shared<ConsoleSink>());
        lg->set_pattern("[%n] %v");
#else
        auto sink = std::make_shared<StderrSink>();
        stderrSink = sink.get();
        auto lg = std::make_shared<spdlog::logger>("imlui", sink);
        lg->set_pattern("%^[%H:%M:%S.%e] [%n] [%l]%$ %v");
#endif
        lg->set_level(spdlog::level::debug);
        auto* list = new std::vector<std::shared_ptr<spdlog::logger>>; // never deleted
        list->push_back(std::move(lg));
        return list;
    }();
    return *all;
}

/// The current logger: loggers().back(), published for the writers.
std::atomic<spdlog::logger*>& current() {
    static std::atomic<spdlog::logger*> slot{loggers().back().get()};
    return slot;
}

spdlog::logger& logger() { return *current().load(std::memory_order_acquire); }

/// Appends to a file opened through std::filesystem::path, so by its UTF-16 name on Windows (spdlog's own file sink
/// takes a narrow name, which Windows reads in the ANSI code page).
class FileSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    explicit FileSink(std::ofstream out) : m_out{std::move(out)} {}

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        spdlog::memory_buf_t formatted;
        formatter_->format(msg, formatted);
        m_out.write(formatted.data(), static_cast<std::streamsize>(formatted.size()));
    }
    void flush_() override { m_out.flush(); }

private:
    std::ofstream m_out;
};

spdlog::level::level_enum toSpd(Level level) {
    switch (level) {
    case Level::Trace: return spdlog::level::trace;
    case Level::Debug: return spdlog::level::debug;
    case Level::Info: return spdlog::level::info;
    case Level::Warn: return spdlog::level::warn;
    case Level::Error: return spdlog::level::err;
    case Level::Critical: return spdlog::level::critical;
    }
    return spdlog::level::info;
}

} // namespace

bool addFileSink(const std::filesystem::path& path) {
    try {
        const platform::LeakIgnoreScope ignore; // kept until the process ends, like every logger (see loggers())
        std::ofstream out{path, std::ios::binary | std::ios::app};
        if (!out) {
            const std::u8string name = path.generic_u8string();
            write(Level::Error, "can't open log file '" + std::string{name.begin(), name.end()} + "'");
            return false;
        }
        auto sink = std::make_shared<FileSink>(std::move(out));
        sink->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%l] %v");
        std::scoped_lock lock{loggerMutex};
        auto& all = loggers();
        all.reserve(all.size() + 1); // the push_back below can't throw once the copy is made
        std::shared_ptr<spdlog::logger> withFile = all.back()->clone(all.back()->name());
        withFile->sinks().push_back(std::move(sink)); // not shared yet: no other thread logs through it
        all.push_back(std::move(withFile));
        current().store(all.back().get(), std::memory_order_release); // published with its sink list complete
    } catch (const std::exception& e) { // spdlog::spdlog_ex, out of memory
        write(Level::Error, std::string{"can't add a log file: "} + e.what());
        return false;
    }
    return true;
}

// Under the lock: a level set while addFileSink copies the logger would otherwise be lost with the old one.
void setLevel(Level level) {
    std::scoped_lock lock{loggerMutex};
    logger().set_level(toSpd(level));
}

bool enabled(Level level) { return logger().should_log(toSpd(level)); }

void write(Level level, std::string_view msg, std::string_view source) {
    spdlog::logger& lg = logger();
    const auto spdLevel = toSpd(level);
    if (!lg.should_log(spdLevel)) return; // before the "[source] msg" formatting below
    if (source.empty()) lg.log(spdLevel, "{}", msg);
    else lg.log(spdLevel, "[{}] {}", source, msg);
    if (level >= Level::Warn) lg.flush();
}

void flush() { logger().flush(); }

void holdConsole([[maybe_unused]] bool hold) {
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    logger(); // makes the sink
    stderrSink->hold(hold);
#endif
}

} // namespace imlui::log
