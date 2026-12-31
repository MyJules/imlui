// surface_frames_test.cpp: which frames on Android's surface are followed by another (imlui.platform.surface_frames).
#include <gtest/gtest.h>

import imlui.platform.surface_frames;

using imlui::platform::SurfaceFrames;

TEST(SurfaceFrames, AFrameOfTheWindowsSizeStays) {
    SurfaceFrames frames;
    EXPECT_TRUE(frames.shown(true));
    EXPECT_TRUE(frames.shown(true));
}

// The app was away: Android may have taken the surface, and the first frame on the next one can be lost.
TEST(SurfaceFrames, TheFirstOneOnANewSurfaceIsDrawnTwice) {
    SurfaceFrames frames;
    for (int visit = 0; visit < 3; ++visit) {
        frames.renewed();
        EXPECT_FALSE(frames.shown(true));
        EXPECT_TRUE(frames.shown(true));
    }
}

// A rotation: the buffer drawn into still has the old size.
TEST(SurfaceFrames, OneOfTheOldSizeIsDrawnAgain) {
    SurfaceFrames frames;
    EXPECT_TRUE(frames.shown(true));
    EXPECT_FALSE(frames.shown(false));
    EXPECT_TRUE(frames.shown(true));
}

TEST(SurfaceFrames, ASurfaceThatNeverFitsLetsTheAppRest) {
    SurfaceFrames frames;
    frames.renewed();
    for (int i = 0; i < SurfaceFrames::maxMisfits; ++i)
        EXPECT_FALSE(frames.shown(false)) << i;
    EXPECT_TRUE(frames.shown(false));
    EXPECT_TRUE(frames.shown(false));
    EXPECT_TRUE(frames.shown(true)); // it fits at last: the next rotation counts from zero
    EXPECT_FALSE(frames.shown(false));
}
