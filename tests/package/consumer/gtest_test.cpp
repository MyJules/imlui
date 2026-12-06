// The app's own C++ tests with the GoogleTest imlui vendors (imlui::gtest_main), for an app that added imlui from
// source: built because this target links it, without imlui's own tests. A test file includes <gtest/gtest.h> (its
// macros can't cross a module boundary) and imports the modules it tests. tests/package/run.cmake runs it.
#include <gtest/gtest.h>

import std;
import imlui.color;

TEST(Consumer, TestsImluiWithGoogleTest) {
    const std::optional<imlui::Color> red = imlui::parseHex("#ff0000");
    ASSERT_TRUE(red.has_value());
    EXPECT_EQ(red->r, 1.0f);
    EXPECT_EQ(red->g, 0.0f);
}
