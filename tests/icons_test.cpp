// Tests for imlui.theme.icons' codepoints: a pack's name -> codepoint table read from its `.codepoints` file (one
// "name hex" pair per line), what iconPackCode() looks names up in, with or without design sizes; a code point beyond
// U+10FFFF is skipped. Without the font, loading needs no ImGui context.
#include <gtest/gtest.h>

import std;

import imlui.resources;
import imlui.resources.mount;
import imlui.theme.icons;
import imlui.test.headless_frame;
import imlui.test.memory_mount;

using namespace imlui;

TEST(Icons, APacksCodepointsAreReadFromItsTable) {
    // Static: the icons keep a pointer to the resources they loaded from, for packs added later.
    static Resources resources;
    ASSERT_TRUE(resources.mount(
        "test:/icons/",
        std::make_shared<test::MemoryMount>(std::initializer_list<std::pair<const std::string, std::string>>{
            {"plain.codepoints", "one 41\ntwo 7ff\nthree e88a\nlast 10ffff\nbeyond 110000\nbad zz\n"},
            {"sized.codepoints", "own_16 e001\nown_20 e002\nown_24 e003\nonly_24 e004\n"}})));
    loadIcons(resources);
    // Removed at the end however the test goes: a later harness would try to load their missing font again.
    struct Remove {
        ~Remove() {
            removeIconPack("codepoints_plain");
            removeIconPack("codepoints_sized");
        }
    } remove;
    addIconPack({.name = "codepoints_plain",
                 .font = "test:/icons/none.ttf",
                 .codepoints = "test:/icons/plain.codepoints",
                 .sizes = {},
                 .centerInk = true});
    addIconPack({.name = "codepoints_sized",
                 .font = "test:/icons/none.ttf",
                 .codepoints = "test:/icons/sized.codepoints",
                 .sizes = {20, 16, 24},
                 .centerInk = true});
    EXPECT_EQ(iconPackCode("codepoints_plain", "one"), 0x41u);
    EXPECT_EQ(iconPackCode("codepoints_plain", "two"), 0x7ffu);
    EXPECT_EQ(iconPackCode("codepoints_plain", "three"), 0xe88au);
    EXPECT_EQ(iconPackCode("codepoints_plain", "last"), 0x10ffffu);
    EXPECT_EQ(iconPackCode("codepoints_plain", "beyond"), 0u); // beyond Unicode: skipped, with a warning
    EXPECT_EQ(iconPackCode("codepoints_plain", "bad"), 0u); // not hex
    EXPECT_EQ(iconPackCode("codepoints_plain", "missing"), 0u);
    EXPECT_EQ(iconPackCode("no_such_pack", "one"), 0u);
    // Design sizes: the size nearest the pixels, a missing size taking the next nearest.
    EXPECT_EQ(iconPackCode("codepoints_sized", "own", 20.0f), 0xe002u);
    EXPECT_EQ(iconPackCode("codepoints_sized", "own", 14.0f), 0xe001u);
    EXPECT_EQ(iconPackCode("codepoints_sized", "own", 18.0f), 0xe002u); // a tie: the size listed first
    EXPECT_EQ(iconPackCode("codepoints_sized", "own", 40.0f), 0xe003u);
    EXPECT_EQ(iconPackCode("codepoints_sized", "only", 16.0f), 0xe004u);
    // No font: nothing draws.
    EXPECT_FALSE(hasIcon("codepoints_plain:one"));
    EXPECT_EQ(iconPackFont("codepoints_plain"), nullptr);
}

// removeIconPack(): the pack goes from the list and from lookups; a second call finds none.
TEST(Icons, ARemovedPackIsGone) {
    addIconPack({.name = "removed_pack",
                 .font = "test:/icons/none.ttf",
                 .codepoints = "test:/icons/none.codepoints",
                 .sizes = {},
                 .centerInk = true});
    ASSERT_NE(findIconPack("removed_pack"), nullptr);
    EXPECT_TRUE(removeIconPack("removed_pack"));
    EXPECT_EQ(findIconPack("removed_pack"), nullptr);
    EXPECT_FALSE(std::ranges::contains(iconPackNames(), std::string{"removed_pack"}));
    EXPECT_FALSE(removeIconPack("removed_pack"));
}

// The packs' fonts go with the atlas they are in, and the resources they were read from with their owner: a harness, or
// the Engine, clears them (clearIcons()) before both go. A pack added after reads nothing until the next loadIcons(),
// where it read the gone resources (a crash, when a test that adds a pack ran after one with a harness).
TEST(Icons, AFinishedHarnessLeavesNoFontsOrResources) {
    {
        test::HeadlessFrame h;
        ASSERT_NE(iconPackFont("material"), nullptr);
    }
    EXPECT_EQ(iconPackFont("material"), nullptr);
    EXPECT_NE(iconPackCode("material", "close"), 0u); // the code points stay
    addIconPack({.name = "late_pack",
                 .font = "test:/icons/none.ttf",
                 .codepoints = "test:/icons/none.codepoints",
                 .sizes = {},
                 .centerInk = true});
    EXPECT_EQ(iconPackFont("late_pack"), nullptr);
    EXPECT_EQ(iconPackCode("late_pack", "one"), 0u);
    EXPECT_TRUE(removeIconPack("late_pack"));

    test::HeadlessFrame next; // loads them again
    EXPECT_NE(iconPackFont("material"), nullptr);
}
