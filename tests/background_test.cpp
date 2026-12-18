// The background runner (imlui.runtime.background): work runs on worker threads, a throwing task is reported on the main
// thread, and a shutdown stops the running tasks' tokens, drops the queued ones, joins the workers (or detaches a
// worker whose task ignores its token) and leaves the runner ready to start a new pool.
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.runtime.background;
import imlui.runtime.main_thread;
import imlui.test.post_waiter;

using namespace imlui;

namespace {

bool hasError(std::string_view part) {
    for (const auto& e : luaui::errors())
        if (e.find(part) != std::string::npos) return true;
    return false;
}

/// Blocks a worker until its stop token is stopped; returns whether it was.
bool waitForStop(const std::stop_token& stop) {
    std::mutex mutex;
    std::condition_variable_any cv;
    std::unique_lock lock{mutex};
    cv.wait(lock, stop, [] { return false; });
    return stop.stop_requested();
}

class BackgroundTest : public ::testing::Test {
protected:
    void SetUp() override {
        shutdownBackground(std::chrono::seconds{10});
        clearPosted();
        luaui::clearErrors();
    }
    void TearDown() override {
        shutdownBackground(std::chrono::seconds{10});
        failWorkerStarts(0);
        clearPosted();
        luaui::clearErrors();
    }
};

} // namespace

TEST_F(BackgroundTest, ThreadLimitIsBetweenTwoAndEight) {
    EXPECT_GE(backgroundThreadLimit(), 2u);
    EXPECT_LE(backgroundThreadLimit(), 8u);
}

TEST_F(BackgroundTest, WorkRunsOnAWorkerThread) {
    std::promise<std::thread::id> ranOn;
    auto future = ranOn.get_future();
    runInBackground([&](std::stop_token stop) {
        EXPECT_FALSE(stop.stop_requested());
        ranOn.set_value(std::this_thread::get_id());
    });
    runInBackground({}); // ignored
    EXPECT_NE(future.get(), std::this_thread::get_id());
}

// Every task runs once, also when there are many more of them than threads.
TEST_F(BackgroundTest, ManyTasksAllRun) {
    constexpr int tasks = 200;
    std::latch finished{tasks};
    std::atomic<int> runs = 0;
    for (int i = 0; i < tasks; ++i)
        runInBackground([&](std::stop_token) {
            ++runs;
            finished.count_down();
        });
    finished.wait();
    EXPECT_EQ(runs, tasks);
}

TEST_F(BackgroundTest, ThrowingTaskIsReportedOnTheMainThread) {
    test::PostWaiter posts;
    runInBackground([](std::stop_token) { throw std::runtime_error("background boom"); });
    runInBackground([](std::stop_token) { throw 42; });
    ASSERT_TRUE(posts.runUntil([] { return luaui::errors().size() >= 2; }));
    EXPECT_TRUE(hasError("background task: background boom"));
    EXPECT_TRUE(hasError("background task: unknown C++ exception"));
}

// All threads busy with tasks that wait for their token, more tasks queued behind them: the shutdown stops the
// running ones' tokens (they return, and the workers are joined) and drops the queued ones without running them.
TEST_F(BackgroundTest, ShutdownStopsRunningTasksAndDropsQueuedOnes) {
    const std::size_t threads = backgroundThreadLimit();
    std::latch started{static_cast<std::ptrdiff_t>(threads)};
    std::atomic<std::size_t> stopped = 0;
    for (std::size_t i = 0; i < threads; ++i)
        runInBackground([&](std::stop_token stop) {
            started.count_down();
            if (waitForStop(stop)) ++stopped;
        });
    started.wait();

    std::atomic<int> queuedRuns = 0;
    auto capture = std::make_shared<int>(0);
    const std::weak_ptr<int> captured = capture;
    for (int i = 0; i < 3; ++i)
        runInBackground([&queuedRuns, capture](std::stop_token) { ++queuedRuns; });
    capture.reset();
    EXPECT_EQ(backgroundTaskCount(), threads + 3);

    shutdownBackground(std::chrono::seconds{10});
    EXPECT_EQ(stopped, threads);
    EXPECT_EQ(queuedRuns, 0);
    EXPECT_TRUE(captured.expired()); // the dropped tasks were destroyed
    EXPECT_EQ(backgroundTaskCount(), 0u);
}

// A task that ignores its token doesn't hold the shutdown past its wait: the worker is detached, finishes the task on
// its own, and the runner starts a new pool for the next work.
TEST_F(BackgroundTest, ShutdownDetachesAWorkerWhoseTaskIgnoresItsToken) {
    auto started = std::make_shared<std::latch>(1);
    auto release = std::make_shared<std::latch>(1);
    auto finished = std::make_shared<std::latch>(1);
    auto sawStop = std::make_shared<std::atomic<bool>>(false);
    runInBackground([=](std::stop_token stop) {
        started->count_down();
        release->wait();
        *sawStop = stop.stop_requested();
        finished->count_down();
    });
    started->wait();
    shutdownBackground(std::chrono::milliseconds{0}); // returns although the task still runs
    EXPECT_EQ(backgroundTaskCount(), 0u);             // the old pool is no longer the runner's

    std::promise<void> ranInNewPool;
    runInBackground([&](std::stop_token stop) {
        EXPECT_FALSE(stop.stop_requested()); // a new pool's token
        ranInNewPool.set_value();
    });
    ranInNewPool.get_future().get();

    release->count_down();
    finished->wait();
    EXPECT_TRUE(*sawStop);
}

TEST_F(BackgroundTest, ShutdownWithoutAPoolDoesNothing) {
    shutdownBackground();
    EXPECT_EQ(backgroundTaskCount(), 0u);
}

// The decode lane has workers of its own: with every worker of the task lane busy, a decode still runs at once.
TEST_F(BackgroundTest, DecodesDontWaitBehindTasks) {
    const std::size_t threads = backgroundThreadLimit();
    std::latch started{static_cast<std::ptrdiff_t>(threads)};
    for (std::size_t i = 0; i < threads + 2; ++i) // every task worker busy, two more tasks queued
        runInBackground([&](std::stop_token stop) {
            started.count_down();
            waitForStop(stop);
        });
    started.wait();
    std::promise<void> decoded;
    runInBackground([&](std::stop_token) { decoded.set_value(); }, BackgroundLane::Decodes);
    EXPECT_EQ(decoded.get_future().wait_for(std::chrono::seconds{10}), std::future_status::ready);
    shutdownBackground(std::chrono::seconds{10});
}

// The decode lane runs at most decodeThreadLimit decodes at once, the newest request first.
TEST_F(BackgroundTest, DecodeLaneRunsTheNewestFirst) {
    static_assert(decodeThreadLimit == 2);
    std::latch started{2};
    std::latch releaseFirst{1};
    std::latch releaseSecond{1};
    for (std::latch* release : {&releaseFirst, &releaseSecond})
        runInBackground(
            [&started, release](std::stop_token) {
                started.count_down();
                release->wait();
            },
            BackgroundLane::Decodes);
    started.wait();
    std::vector<int> order; // filled by one worker at a time (the other stays blocked)
    std::latch finished{3};
    for (int i = 0; i < 3; ++i)
        runInBackground(
            [&, i](std::stop_token) {
                order.push_back(i);
                finished.count_down();
            },
            BackgroundLane::Decodes);
    EXPECT_EQ(backgroundTaskCount(), 5u);
    releaseSecond.count_down(); // one worker drains the queue alone
    finished.wait();
    releaseFirst.count_down();
    // The workers joined before the latches go: the first one may still be in releaseFirst.wait(), reading the latch
    // (ASan on Linux caught it after the test had returned).
    shutdownBackground(std::chrono::seconds{10});
    EXPECT_EQ(order, (std::vector<int>{2, 1, 0}));
}

// No thread for the first worker (the OS has none left): the caller gets the error and the task is dropped, so nothing
// is left counted, and a shutdown doesn't wait for a worker that never was. The next task tries again.
TEST_F(BackgroundTest, AFailedFirstWorkerDropsTheTask) {
    auto capture = std::make_shared<int>(0);
    const std::weak_ptr<int> captured = capture;
    std::atomic<int> runs = 0;
    failWorkerStarts(1);
    EXPECT_THROW(runInBackground([&runs, held = std::move(capture)](std::stop_token) { ++runs; }), std::system_error);
    EXPECT_EQ(backgroundTaskCount(), 0u);
    EXPECT_TRUE(captured.expired());

    const auto before = std::chrono::steady_clock::now();
    shutdownBackground(std::chrono::seconds{5});
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds{4});

    failWorkerStarts(1);
    EXPECT_THROW(runInBackground([&runs](std::stop_token) { ++runs; }), std::system_error);
    std::promise<void> ran;
    runInBackground([&ran](std::stop_token) { ran.set_value(); });
    EXPECT_EQ(ran.get_future().wait_for(std::chrono::seconds{10}), std::future_status::ready);
    shutdownBackground(std::chrono::seconds{10});
    EXPECT_EQ(runs, 0);
}

// No thread for another worker: the ones there are run the task, so it's no error.
TEST_F(BackgroundTest, AFailedExtraWorkerLeavesTheTaskToTheOthers) {
    std::latch started{1};
    std::latch release{1};
    runInBackground([&](std::stop_token) {
        started.count_down();
        release.wait();
    });
    started.wait();
    failWorkerStarts(1);
    std::promise<void> ran;
    EXPECT_NO_THROW(runInBackground([&ran](std::stop_token) { ran.set_value(); }));
    EXPECT_EQ(backgroundTaskCount(), 2u);
    release.count_down();
    EXPECT_EQ(ran.get_future().wait_for(std::chrono::seconds{10}), std::future_status::ready);
    const auto before = std::chrono::steady_clock::now();
    shutdownBackground(std::chrono::seconds{5});
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds{4});
}
