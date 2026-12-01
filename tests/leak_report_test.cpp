// The exit-time leak report (imlui.platform.leak_report): a block allocated after a checkpoint and still live is
// reported, a freed one or one allocated under a LeakIgnoreScope isn't. The report at exit itself is checked by the
// ctest leak_report.exit (leak_report_run.cmake), which runs this executable on the DISABLED_ tests below.
//
// This file also turns the exit report on for the whole test executable: ctest runs each test in its own process, so a
// test that leaves something allocated after every static object was destroyed fails with exit code 3.
#include <gtest/gtest.h>

import std;

import imlui.platform.leak_report;

using namespace imlui::platform;

namespace {

[[maybe_unused]] const bool exitReport = enableExitLeakReport({.who = "imlui_tests", .failExitCode = 3});

/// leaksSince(since) reduced to numbers (and whether the newest block's data shows `text`), so nothing of the report
/// is left on the heap when the caller checks it again.
struct Counts {
    std::size_t blocks = 0;
    std::size_t bytes = 0;
    bool shows = false;
};
Counts countSince(const HeapCheckpoint& since, std::string_view text = {}) {
    const LeakReport report = leaksSince(since);
    const bool shows =
        !text.empty() && !report.sample.empty() && report.sample.front().data.find(text) != std::string::npos;
    return {report.blocks, report.bytes, shows};
}

} // namespace

TEST(LeakReportTest, ReportsALiveBlockAndNotAFreedOne) {
    if (!leakReportsSupported()) GTEST_SKIP() << "no debug CRT: LeakSanitizer covers this elsewhere";
    const HeapCheckpoint since = heapCheckpoint();
    auto* block = new std::array<char, 40>{"leak report test"};
    const Counts live = countSince(since, "<leak report test");
    delete block;
    const Counts freed = countSince(since);
    EXPECT_EQ(live.blocks, 1u);
    EXPECT_EQ(live.bytes, 40u);
    EXPECT_TRUE(live.shows);
    EXPECT_EQ(freed.blocks, 0u);
}

TEST(LeakReportTest, IgnoreScopeLeavesBlocksOut) {
    if (!leakReportsSupported()) GTEST_SKIP() << "no debug CRT";
    const HeapCheckpoint since = heapCheckpoint();
    int* kept = nullptr;
    {
        const LeakIgnoreScope ignore;
        kept = new int{7};
    }
    auto* counted = new int{8};
    const Counts counts = countSince(since);
    delete kept;
    delete counted;
    EXPECT_EQ(counts.blocks, 1u);
    EXPECT_EQ(counts.bytes, sizeof(int));
}

TEST(LeakReportTest, ACheckpointSurvivesItsNeighboursBeingFreed) {
    if (!leakReportsSupported()) GTEST_SKIP() << "no debug CRT";
    // The block allocated just before the checkpoint is freed: the walk must still stop at the checkpoint, not go on
    // to every older block.
    auto* before = new int{1};
    const HeapCheckpoint since = heapCheckpoint();
    delete before;
    EXPECT_EQ(countSince(since).blocks, 0u);
}

TEST(LeakReportTest, Format) {
    EXPECT_EQ(formatLeakReport({}, "x"), "");
    const LeakReport report{.blocks = 3, .bytes = 70, .sample = {{.request = 12, .bytes = 40, .data = "<ab> 61 62"}}};
    EXPECT_EQ(formatLeakReport(report, "app"),
              "[leak report] app: 3 blocks (70 bytes) allocated after startup still live at exit\n"
              "[leak report]   #12 40 bytes <ab> 61 62\n"
              "[leak report]   ... 2 more\n");
}

// Run by leak_report.exit only (--gtest_also_run_disabled_tests): leaks a block on purpose, so the process must print
// the report and exit with 3.
TEST(LeakReportTest, DISABLED_LeaksAtExit) { static_cast<void>(new std::array<char, 24>{"deliberate leak"}); }

// Run by leak_report.exit: a test that frees what it allocates exits with 0 and prints no report.
TEST(LeakReportTest, DISABLED_CleanAtExit) {
    const auto block = std::make_unique<std::array<char, 24>>();
    EXPECT_NE(block, nullptr);
}
