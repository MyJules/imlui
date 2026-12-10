// Tests for imlui.widgets.value_format (the Slider's `format` prop validation).
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.widgets.slider;
import imlui.widgets.value_format;

using imlui::widgets::isValidFloatFormat;

TEST(ValueFormat, AcceptsFloatingConversions) {
    EXPECT_TRUE(isValidFloatFormat("%f"));
    EXPECT_TRUE(isValidFloatFormat("%.2f"));
    EXPECT_TRUE(isValidFloatFormat("%.0f"));
    EXPECT_TRUE(isValidFloatFormat("%e"));
    EXPECT_TRUE(isValidFloatFormat("%.3E"));
    EXPECT_TRUE(isValidFloatFormat("%g"));
    EXPECT_TRUE(isValidFloatFormat("%G"));
    EXPECT_TRUE(isValidFloatFormat("%F"));
}

TEST(ValueFormat, AcceptsFlagsWidthPrecisionAndText) {
    EXPECT_TRUE(isValidFloatFormat("%+.1f"));
    EXPECT_TRUE(isValidFloatFormat("%-8.2f"));
    EXPECT_TRUE(isValidFloatFormat("%08.3f"));
    EXPECT_TRUE(isValidFloatFormat("% #g"));
    EXPECT_TRUE(isValidFloatFormat("%10f"));
    EXPECT_TRUE(isValidFloatFormat("%.f"));
    EXPECT_TRUE(isValidFloatFormat("Volume: %.0f dB"));
}

TEST(ValueFormat, AcceptsEscapedPercentAnywhere) {
    EXPECT_TRUE(isValidFloatFormat("%.0f%%"));
    EXPECT_TRUE(isValidFloatFormat("%%%.1f"));
    EXPECT_TRUE(isValidFloatFormat("%% %g %%"));
}

TEST(ValueFormat, RejectsNoConversion) {
    EXPECT_FALSE(isValidFloatFormat(""));
    EXPECT_FALSE(isValidFloatFormat("value"));
    EXPECT_FALSE(isValidFloatFormat("100%%"));
}

TEST(ValueFormat, RejectsMoreThanOneConversion) {
    EXPECT_FALSE(isValidFloatFormat("%f %f"));
    EXPECT_FALSE(isValidFloatFormat("%.1f/%.1g"));
}

TEST(ValueFormat, RejectsOtherConversions) {
    EXPECT_FALSE(isValidFloatFormat("%d"));
    EXPECT_FALSE(isValidFloatFormat("%i"));
    EXPECT_FALSE(isValidFloatFormat("%s"));
    EXPECT_FALSE(isValidFloatFormat("%n"));
    EXPECT_FALSE(isValidFloatFormat("%p"));
    EXPECT_FALSE(isValidFloatFormat("%x"));
    EXPECT_FALSE(isValidFloatFormat("%c"));
    EXPECT_FALSE(isValidFloatFormat("%a"));
    EXPECT_FALSE(isValidFloatFormat("%.2f %s"));
    EXPECT_FALSE(isValidFloatFormat("%s %.2f"));
}

TEST(ValueFormat, RejectsStarsLengthModifiersAndBrokenSpecs) {
    EXPECT_FALSE(isValidFloatFormat("%*f"));
    EXPECT_FALSE(isValidFloatFormat("%.*f"));
    EXPECT_FALSE(isValidFloatFormat("%Lf"));
    EXPECT_FALSE(isValidFloatFormat("%lf"));
    EXPECT_FALSE(isValidFloatFormat("%1$f"));
    EXPECT_FALSE(isValidFloatFormat("%.2"));
    EXPECT_FALSE(isValidFloatFormat("%"));
    EXPECT_FALSE(isValidFloatFormat("%.2f%"));
    EXPECT_FALSE(isValidFloatFormat("%.1.2f"));
}

TEST(ValueFormat, RejectsHugeWidthOrPrecision) {
    EXPECT_TRUE(isValidFloatFormat("%99.99f"));
    EXPECT_FALSE(isValidFloatFormat("%100f"));
    EXPECT_FALSE(isValidFloatFormat("%.100f"));
    EXPECT_FALSE(isValidFloatFormat("%.99999999999f"));
}

// An invalid Slider format is a script error (the error overlay), reported once per format, and the default is used.
TEST(ValueFormat, AnInvalidSliderFormatIsAScriptErrorOnce) {
    imlui::luaui::clearErrors();
    for (int i = 0; i < 3; ++i)
        EXPECT_STREQ(imlui::widgets::checkedSliderFormat("%d apples"), imlui::widgets::defaultValueFormat);
    EXPECT_STREQ(imlui::widgets::checkedSliderFormat("%.1f"), "%.1f");
    const std::vector<std::string>& errors = imlui::luaui::errors();
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_NE(errors[0].find(R"(Slider: invalid format "%d apples")"), std::string::npos) << errors[0];
    imlui::luaui::clearErrors();
}
