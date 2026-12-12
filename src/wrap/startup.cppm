// The startup timeline: what a program does from the process's start to its first frame on screen, phase by phase, and
// its memory then and once it settled. A tool for imlui's developers (docs/development.md, "Startup timeline"): off
// unless the environment has IMLUI_STARTUP_TIMES (not empty, not 0), and then logged at info level.
//
//   import imlui.platform.startup;
//   imlui::startup::mark("fonts");   // the time since the process started, and what the phase before it took
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // GetProcessTimes, GetSystemTimePreciseAsFileTime
#endif

export module imlui.platform.startup;

import std;
import imlui.log;
import imlui.platform.memory;

export namespace imlui::startup {

/// Whether the timeline is on: the environment's IMLUI_STARTUP_TIMES, read once.
[[nodiscard]] bool enabled();
/// Marks the end of the phase `name`, in ms since the process started. Nothing when the timeline is off or was
/// reported already.
void mark(std::string_view name);
/// Milliseconds since the process started (the timeline's clock), from any thread.
[[nodiscard]] double now();
/// Logs the timeline once: each phase, what it took and the memory at its end. Called after the first frame is on screen.
void report();
/// Logs the process's memory once more, as `label` ("at rest"), with `detail` (what the program can tell of its own).
/// Nothing when the timeline is off.
void reportMemory(std::string_view label, std::string_view detail = {});

} // namespace imlui::startup

module :private;

namespace imlui::startup {

namespace {

struct Mark {
    std::string name;
    double ms = 0;
    std::optional<std::size_t> privateBytes;
};

/// Milliseconds since the process was created: from the OS's creation time on Windows (so the loader's and the C
/// runtime's start count too), else since this module's first use.
double sinceStart() {
#if defined(_WIN32)
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        FILETIME now{};
        GetSystemTimePreciseAsFileTime(&now);
        const auto ticks = [](FILETIME t) {
            return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
        };
        return static_cast<double>(ticks(now) - ticks(created)) / 10'000.0; // 100 ns ticks
    }
#endif
    static const auto first = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - first).count();
}

std::vector<Mark>& marks() {
    static std::vector<Mark> list;
    return list;
}
bool reported = false;

std::string megabytes(std::optional<std::size_t> bytes) {
    return bytes ? std::format("{:.1f} MB", static_cast<double>(*bytes) / (1024.0 * 1024.0)) : std::string{"?"};
}

/// Marks the start of the program's static initializers: this one runs before the others (init_priority), so the
/// timeline tells the OS's loader (the time before it) from the initializers (the time after it, until main).
struct FirstInitializer {
    FirstInitializer();
};
[[gnu::init_priority(101)]] FirstInitializer firstInitializer;

} // namespace

double now() { return sinceStart(); }

bool enabled() {
    static const bool on = [] {
        // MSVC's CRT deprecates getenv: read once, nothing changes the environment meanwhile (as config.cpp does).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        const char* v = std::getenv("IMLUI_STARTUP_TIMES");
#pragma clang diagnostic pop
        return v && *v && std::string_view{v} != "0";
    }();
    return on;
}

void mark(std::string_view name) {
    if (!enabled() || reported) return;
    marks().push_back({std::string{name}, sinceStart(), platform::privateBytes()});
}

void report() {
    if (!enabled() || reported) return;
    reported = true;
    std::string text = "startup timeline (ms since the process started; the phase's own time; private bytes after it):";
    double before = 0;
    for (const Mark& m : marks()) {
        text += std::format("\n  {:>8.1f}  {:>+7.1f}  {:>9}  {}", m.ms, m.ms - before, megabytes(m.privateBytes), m.name);
        before = m.ms;
    }
    log::info("{}", text);
}

FirstInitializer::FirstInitializer() { mark("the OS's loader (DLLs), until the static initializers"); }

void reportMemory(std::string_view label, std::string_view detail) {
    if (!enabled()) return;
    log::info("memory {} ({:.1f} ms): private {}, private working set {}, heaps {}{}{}", label, sinceStart(),
              megabytes(platform::privateBytes()), megabytes(platform::privateWorkingSet()),
              megabytes(platform::heapBytes()), detail.empty() ? "" : "; ", detail);
}

} // namespace imlui::startup
