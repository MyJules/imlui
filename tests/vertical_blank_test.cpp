// imlui.platform.vertical_blank: when a frame waits for the display after its swap, and for how long at most
// (longestWait), also over many frames with the two ways a driver waits for the display. The wait itself needs a
// window.
#include <gtest/gtest.h>

import std;

import imlui.platform.vertical_blank;

namespace {

using imlui::platform::VerticalBlank;
using Ended = VerticalBlank::Ended;

TEST(VerticalBlankTest, WaitsARefreshAtMostAndALittle) {
    for (const int hz : {24, 60, 144, 1000}) {
        const double refresh = 1.0 / hz;
        for (const Ended last : {Ended::Blank, Ended::Skipped}) {
            EXPECT_DOUBLE_EQ(VerticalBlank::longestWait(0.0, hz, last), 1.1 * refresh) << hz;
            EXPECT_DOUBLE_EQ(VerticalBlank::longestWait(0.8 * refresh, hz, last), 1.1 * refresh) << hz;
        }
    }
}

// A frame that took its refresh (a slow one, a driver that waits in the swap, the first after a pause) isn't delayed to
// the blank after the next.
TEST(VerticalBlankTest, AFrameThatTookARefreshIsNotWaitedFor) {
    constexpr double refresh = 1.0 / 60;
    constexpr double inf = std::numeric_limits<double>::infinity();
    for (const Ended last : {Ended::Blank, Ended::TimedOut, Ended::Skipped})
        for (const double frame : {0.96 * refresh, refresh, 1.1 * refresh, 100.0, inf, -1.0, std::nan("")})
            EXPECT_EQ(VerticalBlank::longestWait(frame, 60, last), 0.0) << frame;
    // After such a frame, only a clearly shorter one is.
    EXPECT_GT(VerticalBlank::longestWait(0.9 * refresh, 60, Ended::Blank), 0.0);
    EXPECT_EQ(VerticalBlank::longestWait(0.9 * refresh, 60, Ended::Skipped), 0.0);
}

// A display that doesn't blank (asleep): the frames stay a refresh apart.
TEST(VerticalBlankTest, WithoutABlankTheFramesGoOnARefreshApart) {
    constexpr double refresh = 1.0 / 60;
    for (const double frame : {0.0, 0.001, 0.5 * refresh, 0.9 * refresh})
        EXPECT_DOUBLE_EQ(frame + VerticalBlank::longestWait(frame, 60, Ended::TimedOut), refresh);
}

TEST(VerticalBlankTest, AnUnknownRefreshRateIsNotWaitedFor) {
    for (const int hz : {std::numeric_limits<int>::min(), -1, 0, 1, 23, 1001, std::numeric_limits<int>::max()})
        EXPECT_EQ(VerticalBlank::longestWait(0.001, hz, Ended::Blank), 0.0) << hz;
}

/// How a driver waits for the display with a swap interval of 1.
enum class Driver {
    OwnThread, ///< the swap returns at once, and the next frame's first GL call blocks until the display took it
    InSwap     ///< the swap returns when the display took the frame
};

struct Run {
    double framesPerRefresh = 0.0;
    double blockedPerRefresh = 0.0; ///< the share of the time spent in that GL call, in which the driver spins
};

/// `frames` frames that take `work` refreshes each (the times are in refreshes, the blanks at 1, 2, ...), without or
/// with VerticalBlank's waits. The first ones start anywhere between two blanks.
Run simulate(Driver driver, double work, bool waits, double start, int frames = 2000) {
    constexpr int hz = 100;
    constexpr double wakeUp = 0.005; // how late a sleeping thread runs again
    const auto nextBlank = [](double t) { return std::floor(t) + 1.0; };
    double now = start, taken = 0.0, lastEnd = -1e6, blockedSum = 0.0; // `taken`: when the display took the last frame
    Ended last = Ended::Skipped;
    for (int i = 0; i < frames; ++i) {
        now += work;
        const double blocked = driver == Driver::OwnThread ? std::max(0.0, taken - now) : 0.0;
        now += blocked;
        blockedSum += blocked;
        taken = nextBlank(now);
        if (driver == Driver::InSwap) now = taken;
        if (!waits) continue;
        const double longest = VerticalBlank::longestWait((now - lastEnd - blocked) / hz, hz, last) * hz;
        last = Ended::Skipped;
        if (longest > 0.0) {
            const double blank = nextBlank(now);
            last = blank - now <= longest ? Ended::Blank : Ended::TimedOut;
            now = last == Ended::Blank ? blank + wakeUp : now + longest;
        }
        lastEnd = now;
    }
    return {frames / (now - start), blockedSum / (now - start)};
}

// Whatever a frame costs and wherever the first one starts, the waits cost no frames.
TEST(VerticalBlankTest, TheWaitsCostNoFrames) {
    for (const Driver driver : {Driver::OwnThread, Driver::InSwap})
        for (const double start : {0.0, 0.03, 0.5, 0.97})
            for (double work = 0.01; work < 2.5; work += 0.01) {
                const double without = simulate(driver, work, false, start).framesPerRefresh;
                const double with = simulate(driver, work, true, start).framesPerRefresh;
                EXPECT_NEAR(with, without, 0.01) << work << " refreshes a frame, from " << start;
            }
}

// They take over the driver's: what is left of its spinning is the first frame's.
TEST(VerticalBlankTest, TheWaitsReplaceTheDriversSpinning) {
    for (const double start : {0.0, 0.03, 0.5, 0.97})
        for (const double work : {0.02, 0.1, 0.5, 0.8}) {
            EXPECT_NEAR(simulate(Driver::OwnThread, work, false, start).blockedPerRefresh, 1.0 - work, 0.01);
            EXPECT_LT(simulate(Driver::OwnThread, work, true, start).blockedPerRefresh, 0.001) << work << ", " << start;
        }
}

} // namespace
