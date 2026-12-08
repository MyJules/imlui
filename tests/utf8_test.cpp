// imlui.platform.utf8: what is well-formed UTF-8, and the repair of what isn't (the Linux notifications hand it to
// libdbus, which ends the process over a malformed string).
#include <gtest/gtest.h>

import std;

import imlui.platform.utf8;

using imlui::platform::repairUtf8;
using imlui::platform::validUtf8;

namespace {

constexpr std::string_view replacement = "\xEF\xBF\xBD";

TEST(Utf8, WellFormedTextStays) {
    for (const std::string_view s : {std::string_view{""}, std::string_view{"plain"}, std::string_view{"a\0b", 3},
                                     std::string_view{"\xC2\x80 \xDF\xBF"}, std::string_view{"\xE0\xA0\x80\xED\x9F\xBF"},
                                     std::string_view{"\xEE\x80\x80\xEF\xBF\xBF"},
                                     std::string_view{"\xF0\x90\x80\x80\xF4\x8F\xBF\xBF"}}) {
        EXPECT_TRUE(validUtf8(s)) << s;
        EXPECT_EQ(repairUtf8(s), s);
    }
}

TEST(Utf8, MalformedPartsBecomeReplacementCharacters) {
    const std::string r{replacement};
    // The text, and what the repair gives.
    const std::vector<std::pair<std::string, std::string>> cases{
        {"caf\xE9", "caf" + r},                  // Latin-1
        {"\xE9t\xE9", r + "t" + r},              // a lead byte before an ASCII one
        {"a\x80z", "a" + r + "z"},               // a lone continuation byte
        {"\xC0\xAF", r + r},                     // an overlong form
        {"\xE0\x80\xAF", r + r + r},             // another
        {"\xED\xA0\x80", r + r + r},             // a surrogate
        {"\xF4\x90\x80\x80", r + r + r + r},     // past U+10FFFF
        {"\xFF\xFE", r + r},                     // never in UTF-8
        {"x\xE2\x82", "x" + r},                  // a character cut off at the end: one replacement
        {"\xF0\x9F\x98 ok", r + " ok"},          // and in the middle
    };
    for (const auto& [text, repaired] : cases) {
        EXPECT_FALSE(validUtf8(text)) << testing::PrintToString(text);
        EXPECT_EQ(repairUtf8(text), repaired) << testing::PrintToString(text);
        EXPECT_TRUE(validUtf8(repairUtf8(text)));
    }
}

} // namespace
