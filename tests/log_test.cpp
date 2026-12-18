// Tests for imlui's logger (imlui.log): the line formats of stderr and of a log file, the level names, a source tag,
// level filtering (a message at a level that's off is never formatted, in C++ and Lua), the file sink (a name outside
// the ANSI code page, appending, a file that can't be opened reported without an exception), holding stderr's lines,
// no color codes when stderr isn't a terminal, and lines from several threads, while a file sink is added too.
//
// stderr is read with GoogleTest's CaptureStderr, which points stderr at a file: so no color, as for any redirection.
// A file sink stays open for the rest of the test process (each test runs in its own under ctest, imlui_tests alone
// runs them all in one), so every test's file has a fixed name in the temp folder, replaced at its start, and a test
// looks only for its own lines in it.
#include <gtest/gtest.h>

#if !defined(_WIN32)
#include <time.h> // localtime_r, tm_gmtoff: libc++ as LLVM ships it has no time zone database (no current_zone)
#endif

import std;

import imlui.log;
import imlui.platform.leak_report;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

namespace fs = std::filesystem;
namespace capture = ::testing::internal;

/// Counts how often std::format formats it.
struct Counted {
    int* formats;
};

/// Restores the default level (debug) however the test ends.
struct LevelGuard {
    explicit LevelGuard(log::Level level) { log::setLevel(level); }
    ~LevelGuard() { log::setLevel(log::Level::Debug); }
    LevelGuard(const LevelGuard&) = delete;
    LevelGuard& operator=(const LevelGuard&) = delete;
};

std::string contents(const fs::path& file) {
    std::ifstream in{file, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

/// `text`'s lines, without their "\r\n" or "\n".
std::vector<std::string> lines(std::string_view text) {
    std::vector<std::string> out;
    for (const auto part : std::views::split(text, '\n')) {
        std::string line{part.begin(), part.end()};
        if (line.ends_with('\r')) line.pop_back();
        out.push_back(std::move(line));
    }
    if (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

/// The lines of `text` that contain `part`.
std::vector<std::string> linesWith(std::string_view text, std::string_view part) {
    std::vector<std::string> out;
    for (std::string& line : lines(text))
        if (line.contains(part)) out.push_back(std::move(line));
    return out;
}

/// A log file named `name` in the temp folder, removed first (if it is open still, the test's lines are appended).
fs::path freshLogFile(std::u8string_view name) {
    const fs::path file = fs::temp_directory_path() / fs::path{name};
    std::error_code ec;
    fs::remove(file, ec);
    return file;
}

/// Now in local time, not the logger's way: on Windows from the standard library's time zones (the database it loads
/// stays until the process ends: left out of the exit leak report), elsewhere from the C library's offset from UTC,
/// as libc++ has no time zone database there.
std::chrono::local_time<std::chrono::system_clock::duration> localNow() {
    const auto now = std::chrono::system_clock::now();
#if defined(_WIN32)
    const platform::LeakIgnoreScope ignore;
    return std::chrono::current_zone()->to_local(now);
#else
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    tm local{};
    localtime_r(&t, &local);
    return std::chrono::local_time<std::chrono::system_clock::duration>{now.time_since_epoch() +
                                                                       std::chrono::seconds{local.tm_gmtoff}};
#endif
}

/// Seconds since local midnight, now.
long long localSecondOfDay() {
    const auto local = localNow();
    return std::chrono::duration_cast<std::chrono::seconds>(local - std::chrono::floor<std::chrono::days>(local))
        .count();
}

/// stderr's prefix: "[HH:MM:SS.mmm] [imlui] [level]".
const std::regex stderrLine{R"(^\[(\d{2}):(\d{2}):(\d{2})\.\d{3}\] \[imlui\] \[([a-z]+)\] (.*)$)"};
/// A log file's: "[YYYY-MM-DD HH:MM:SS.mmm] [imlui] [level]".
const std::regex fileLine{
    R"(^\[(\d{4})-(\d{2})-(\d{2}) (\d{2}):(\d{2}):(\d{2})\.\d{3}\] \[imlui\] \[([a-z]+)\] (.*)$)"};

} // namespace

template <> struct std::formatter<Counted> : std::formatter<std::string_view> {
    auto format(const Counted& c, std::format_context& ctx) const {
        ++*c.formats;
        return std::formatter<std::string_view>::format("counted", ctx);
    }
};

TEST(Log, ADisabledLevelIsNotFormatted) {
    const LevelGuard level{log::Level::Info};
    EXPECT_FALSE(log::enabled(log::Level::Trace));
    EXPECT_FALSE(log::enabled(log::Level::Debug));
    EXPECT_TRUE(log::enabled(log::Level::Info));
    EXPECT_TRUE(log::enabled(log::Level::Error));
    int formats = 0;
    log::trace("{}", Counted{&formats});
    log::debug("{}", Counted{&formats});
    EXPECT_EQ(formats, 0);
    log::info("{}", Counted{&formats});
    EXPECT_EQ(formats, 1);
}

TEST(Log, CriticalIsFormattedOnlyWhenEnabled) {
    int formats = 0;
    {
        const LevelGuard level{log::Level::Critical};
        EXPECT_FALSE(log::enabled(log::Level::Error));
        EXPECT_TRUE(log::enabled(log::Level::Critical));
        log::error("{}", Counted{&formats});
        EXPECT_EQ(formats, 0);
        log::critical("{}", Counted{&formats});
        EXPECT_EQ(formats, 1);
    }
}

TEST(Log, TheDefaultLevelIsDebug) {
    EXPECT_FALSE(log::enabled(log::Level::Trace));
    EXPECT_TRUE(log::enabled(log::Level::Debug));
}

// log.* and print() in Lua: at a level that's off, neither string.format nor the arguments' __tostring runs, and
// native.log doesn't convert its message either.
TEST(Log, LuaSkipsDisabledLevelsBeforeFormatting) {
    test::HeadlessFrame frame;
    const LevelGuard level{log::Level::Warn};
    EXPECT_EQ(frame.run(R"(
        local calls = 0
        local loud = setmetatable({}, { __tostring = function() calls = calls + 1; return "loud" end })
        assert(log.enabled("debug") == false and log.enabled("info") == false and log.enabled("warn") == true)
        log.debug(loud)
        log.debug("%s", loud)
        log.info("%s %s", loud, loud)
        print(loud)
        require("imlui.native").log("info", loud)
        assert(calls == 0, "a disabled level formatted its message " .. calls .. " times")
        log.warn("%s", loud)
        assert(calls == 1, "an enabled level formats: " .. calls)
    )"),
              "");
}

// "[HH:MM:SS.mmm] [imlui] [warning] msg", in local time, one line.
TEST(Log, StderrLineFormat) {
    const long long before = localSecondOfDay();
    capture::CaptureStderr();
    log::warn("the stderr format {}", 7);
    const std::string out = capture::GetCapturedStderr();
    const long long after = localSecondOfDay();
    const std::vector<std::string> all = lines(out);
    ASSERT_EQ(all.size(), 1u) << out;
    std::smatch m;
    ASSERT_TRUE(std::regex_match(all[0], m, stderrLine)) << all[0];
    EXPECT_EQ(m[4], "warning");
    EXPECT_EQ(m[5], "the stderr format 7");
    const long long at = std::stoll(m[1]) * 3600 + std::stoll(m[2]) * 60 + std::stoll(m[3]);
    if (after >= before) { // not across midnight
        EXPECT_GE(at, before) << "local time";
        EXPECT_LE(at, after) << "local time";
    }
}

TEST(Log, LevelNames) {
    const LevelGuard level{log::Level::Trace};
    capture::CaptureStderr();
    for (const log::Level l : {log::Level::Trace, log::Level::Debug, log::Level::Info, log::Level::Warn,
                               log::Level::Error, log::Level::Critical})
        log::write(l, "named");
    const std::string out = capture::GetCapturedStderr();
    const std::vector<std::string> all = lines(out);
    ASSERT_EQ(all.size(), 6u) << out;
    const std::array<std::string, 6> names{"trace", "debug", "info", "warning", "error", "critical"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        std::smatch m;
        ASSERT_TRUE(std::regex_match(all[i], m, stderrLine)) << all[i];
        EXPECT_EQ(m[4], names[i]);
        EXPECT_EQ(m[5], "named");
    }
}

TEST(Log, ASourceTagsTheMessage) {
    capture::CaptureStderr();
    log::write(log::Level::Info, "from a script", "lua");
    const std::string out = capture::GetCapturedStderr();
    EXPECT_TRUE(out.contains("] [imlui] [info] [lua] from a script")) << out;
}

TEST(Log, ALevelThatIsOffWritesNothing) {
    const LevelGuard level{log::Level::Warn};
    capture::CaptureStderr();
    log::write(log::Level::Info, "not shown");
    log::info("not shown either");
    log::write(log::Level::Error, "shown");
    const std::string out = capture::GetCapturedStderr();
    const std::vector<std::string> all = lines(out);
    ASSERT_EQ(all.size(), 1u) << out;
    EXPECT_TRUE(all[0].ends_with("[error] shown")) << out;
}

// stderr is a file here: no escape codes, at any level (a terminal would color the time, the name and the level).
TEST(Log, NoColorWhenStderrIsNotATerminal) {
    const LevelGuard level{log::Level::Trace};
    capture::CaptureStderr();
    for (const log::Level l : {log::Level::Trace, log::Level::Debug, log::Level::Info, log::Level::Warn,
                               log::Level::Error, log::Level::Critical})
        log::write(l, "plain");
    const std::string out = capture::GetCapturedStderr();
    EXPECT_EQ(lines(out).size(), 6u) << out;
    EXPECT_FALSE(out.contains('\x1b')) << out;
}

// The sink stays open for the rest of the test process, see the top.
TEST(Log, FileSinkTakesAnyFileName) {
    const fs::path file = freshLogFile(u8"imlui_log_test_журнал_日本.log");
    ASSERT_TRUE(log::addFileSink(file));
    log::warn("written to the file sink {}", 42);
    EXPECT_TRUE(fs::exists(file));
    EXPECT_NE(contents(file).find("written to the file sink 42"), std::string::npos);
}

// "[YYYY-MM-DD HH:MM:SS.mmm] [imlui] [info] msg", today's local date, no color, lines ending as the platform's do.
TEST(Log, FileLineFormat) {
    const fs::path file = freshLogFile(u8"imlui_log_test_format.log");
    ASSERT_TRUE(log::addFileSink(file));
    const auto today = std::chrono::year_month_day{std::chrono::floor<std::chrono::days>(localNow())};
    log::info("the file format {}", "here");
    log::write(log::Level::Error, "tagged", "sdl");
    log::flush();
    const std::string text = contents(file);
#if defined(_WIN32)
    EXPECT_TRUE(text.contains("the file format here\r\n")) << text;
#else
    EXPECT_TRUE(text.contains("the file format here\n")) << text;
    EXPECT_FALSE(text.contains('\r')) << text;
#endif
    EXPECT_FALSE(text.contains('\x1b')) << text;
    const std::vector<std::string> mine = linesWith(text, "the file format here");
    ASSERT_EQ(mine.size(), 1u) << text;
    std::smatch m;
    ASSERT_TRUE(std::regex_match(mine[0], m, fileLine)) << mine[0];
    EXPECT_EQ(m[7], "info");
    EXPECT_EQ(m[8], "the file format here");
    const auto day = std::chrono::year_month_day{std::chrono::year{std::stoi(m[1])},
                                                 std::chrono::month{static_cast<unsigned>(std::stoi(m[2]))},
                                                 std::chrono::day{static_cast<unsigned>(std::stoi(m[3]))}};
    EXPECT_TRUE(day == today || std::chrono::sys_days{day} == std::chrono::sys_days{today} + std::chrono::days{1})
        << mine[0]; // the day may change between the two
    const std::vector<std::string> tagged = linesWith(text, "tagged");
    ASSERT_EQ(tagged.size(), 1u) << text;
    EXPECT_TRUE(tagged[0].ends_with("] [imlui] [error] [sdl] tagged")) << tagged[0];
}

TEST(Log, FileSinkAppends) {
    const fs::path file = freshLogFile(u8"imlui_log_test_append.log");
    {
        std::ofstream earlier{file, std::ios::binary};
        earlier << "an earlier run\n";
    }
    ASSERT_TRUE(log::addFileSink(file));
    log::warn("this run");
    const std::string text = contents(file);
    EXPECT_TRUE(text.starts_with("an earlier run\n")) << text;
    EXPECT_EQ(linesWith(text, "this run").size(), 1u) << text;
}

// The logger is never freed, so what a hold left in it would be in every terminal app's leak report at exit.
TEST(Log, HoldingTheConsoleLeavesNothingAllocated) {
    log::info("makes the logger");
    const platform::HeapCheckpoint since = platform::heapCheckpoint();
    log::holdConsole(false); // none was held: a terminal app that ends before it opens its screen
    log::holdConsole(true);
    log::info("waits");
    log::holdConsole(false);
    EXPECT_EQ(platform::leaksSince(since).blocks, 0u);
}

TEST(Log, HeldLinesComeOutInOrderWhenTheHoldEnds) {
    capture::CaptureStderr();
    log::holdConsole(true);
    log::info("held {}", 1);
    log::write(log::Level::Warn, "held 2", "lua");
    log::error("held {}", 3);
    log::flush();
    EXPECT_EQ(capture::GetCapturedStderr(), "") << "nothing while held";
    capture::CaptureStderr();
    log::holdConsole(false);
    const std::string out = capture::GetCapturedStderr();
    const std::vector<std::string> all = lines(out);
    ASSERT_EQ(all.size(), 3u) << out;
    for (const std::string& line : all)
        EXPECT_TRUE(std::regex_match(line, stderrLine)) << line;
    EXPECT_TRUE(all[0].ends_with("[info] held 1")) << out;
    EXPECT_TRUE(all[1].ends_with("[warning] [lua] held 2")) << out;
    EXPECT_TRUE(all[2].ends_with("[error] held 3")) << out;
    capture::CaptureStderr();
    log::info("after the hold");
    EXPECT_EQ(lines(capture::GetCapturedStderr()).size(), 1u) << "written at once again";
}

TEST(Log, AHoldKeepsTheLast1000Lines) {
    log::holdConsole(true);
    for (int i = 0; i < 1005; ++i)
        log::info("line {}", i);
    capture::CaptureStderr();
    log::holdConsole(false);
    const std::string out = capture::GetCapturedStderr();
    const std::vector<std::string> all = lines(out);
    ASSERT_EQ(all.size(), 1000u);
    EXPECT_TRUE(all.front().ends_with("] line 5")) << all.front();
    EXPECT_TRUE(all.back().ends_with("] line 1004")) << all.back();
}

TEST(Log, AFileIsNotHeld) {
    const fs::path file = freshLogFile(u8"imlui_log_test_held.log");
    ASSERT_TRUE(log::addFileSink(file));
    log::holdConsole(true);
    log::info("in the file while held");
    log::flush();
    const std::string text = contents(file);
    log::holdConsole(false);
    EXPECT_EQ(linesWith(text, "in the file while held").size(), 1u) << text;
}

TEST(Log, FileSinkThatCantBeOpenedIsReported) {
    const fs::path missing = fs::temp_directory_path() / "imlui_no_such_folder_for_logs" / "sub" / "x.log";
    bool added = true;
    capture::CaptureStderr();
    EXPECT_NO_THROW(added = log::addFileSink(missing));
    EXPECT_FALSE(added);
    log::info("logging goes on");
    const std::string out = capture::GetCapturedStderr();
    const std::vector<std::string> reported = linesWith(out, "can't open log file");
    ASSERT_EQ(reported.size(), 1u) << out;
    EXPECT_TRUE(reported[0].contains("] [imlui] [error] can't open log file '")) << out;
    EXPECT_TRUE(reported[0].contains("imlui_no_such_folder_for_logs/sub/x.log': ")) << out << " (the name, then why)";
    EXPECT_EQ(linesWith(out, "logging goes on").size(), 1u) << out;
}

// Several threads at once: every line whole (no two mixed, none cut) and none lost, on stderr and in a file.
TEST(Log, LinesFromSeveralThreadsDontMix) {
    const fs::path file = freshLogFile(u8"imlui_log_test_threads.log");
    ASSERT_TRUE(log::addFileSink(file));
    constexpr int threads = 8;
    constexpr int perThread = 300;
    const std::string padding(150, 'x'); // long lines: more to mix
    capture::CaptureStderr();
    {
        std::vector<std::jthread> writers;
        for (int t = 0; t < threads; ++t)
            writers.emplace_back([&, t] {
                for (int i = 0; i < perThread; ++i)
                    log::info("thread {} line {} {}", t, i, padding);
            });
    }
    log::flush();
    const std::string out = capture::GetCapturedStderr();
    const auto check = [&](std::string_view text, const std::regex& format, std::size_t messageGroup) {
        std::set<std::pair<int, int>> seen;
        const std::regex message{R"(^thread (\d+) line (\d+) (x+)$)"};
        for (const std::string& line : linesWith(text, "thread ")) {
            std::smatch m;
            ASSERT_TRUE(std::regex_match(line, m, format)) << line;
            const std::string msg = m[messageGroup];
            std::smatch parts;
            ASSERT_TRUE(std::regex_match(msg, parts, message)) << line;
            EXPECT_EQ(parts[3].length(), 150) << line;
            EXPECT_TRUE(seen.emplace(std::stoi(parts[1]), std::stoi(parts[2])).second) << "twice: " << line;
        }
        EXPECT_EQ(seen.size(), static_cast<std::size_t>(threads * perThread));
    };
    check(out, stderrLine, 5);
    check(contents(file), fileLine, 8);
}

// A file sink added while other threads log: no crash or race (the asan preset runs it too), and the file gets whole
// lines from then on.
TEST(Log, AFileSinkCanBeAddedWhileThreadsLog) {
    const fs::path file = freshLogFile(u8"imlui_log_test_added_late.log");
    std::atomic<bool> stop{false};
    std::atomic<int> written{0};
    capture::CaptureStderr(); // the writers' lines: not into the test's output
    {
        std::vector<std::jthread> writers;
        for (int t = 0; t < 4; ++t)
            writers.emplace_back([&, t] {
                for (int i = 0; !stop.load(); ++i) {
                    log::info("late thread {} line {}", t, i);
                    written.fetch_add(1);
                }
            });
        while (written.load() < 200)
            std::this_thread::yield();
        EXPECT_TRUE(log::addFileSink(file));
        const int at = written.load();
        while (written.load() < at + 400)
            std::this_thread::yield();
        stop = true;
    }
    log::flush();
    capture::GetCapturedStderr();
    const std::vector<std::string> mine = linesWith(contents(file), "late thread ");
    EXPECT_GE(mine.size(), 300u) << "lines after the sink was added";
    for (const std::string& line : mine)
        EXPECT_TRUE(std::regex_match(line, fileLine)) << line;
}
