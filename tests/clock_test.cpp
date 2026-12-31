// Tests for imlui.runtime.clock's DeviceWait: over once its time has passed on the app clock and in real time.
#include <gtest/gtest.h>

import std;

import imlui.runtime.clock;

using namespace imlui;

namespace {

/// The app clock is the test's; real time runs by itself, far less than the hours used here.
class DeviceWaitTest : public ::testing::Test {
protected:
    void SetUp() override {
        setClockSource([this] { return m_now; });
    }
    void TearDown() override { setClockSource({}); }

    static constexpr double hour = 3600;
    double m_now = 0;
};

TEST_F(DeviceWaitTest, NeedsTheAppsTimeAndRealTime) {
    const DeviceWait wait{hour};
    EXPECT_FALSE(wait.over());
    m_now += 2 * hour;
    EXPECT_FALSE(wait.over());
    EXPECT_GT(wait.left(), hour / 2);
    EXPECT_LE(wait.left(), hour);
    advanceRealTime(hour);
    EXPECT_TRUE(wait.over());
    EXPECT_EQ(wait.left(), 0);
}

TEST_F(DeviceWaitTest, RealTimeAloneIsNotEnough) {
    const DeviceWait wait{hour};
    advanceRealTime(2 * hour);
    EXPECT_FALSE(wait.over());
    EXPECT_EQ(wait.left(), hour);
    m_now += hour;
    EXPECT_TRUE(wait.over());
}

TEST_F(DeviceWaitTest, OneThatWasNotBegunIsOver) {
    EXPECT_TRUE(DeviceWait{}.over());
    EXPECT_EQ(DeviceWait{}.left(), 0);
}

TEST_F(DeviceWaitTest, RealTimeNeverGoesBack) {
    const DeviceWait wait{hour};
    m_now += hour;
    advanceRealTime(hour);
    advanceRealTime(-2 * hour);
    advanceRealTime(-std::numeric_limits<double>::infinity());
    advanceRealTime(std::numeric_limits<double>::quiet_NaN());
    EXPECT_TRUE(wait.over());
}

} // namespace
