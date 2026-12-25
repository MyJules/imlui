// absolute_path_test.cpp: absolutePath(), a file name of the command line made a full path from the folder the program
// was started in, through the headless frame harness.
#include <gtest/gtest.h>

import std;

import imlui.test.headless_frame;

namespace fs = std::filesystem;

namespace {

std::string utf8(fs::path path) {
    const std::u8string text = path.make_preferred().u8string();
    return {text.begin(), text.end()};
}

class AbsolutePathTest : public ::testing::Test {
protected:
    void TearDown() override { fs::current_path(m_started); }

    /// absolutePath(`path`): raised, as run() returns what is, without a place.
    std::string absolute(const std::string& path) { return m_h.run("error(absolutePath([==[" + path + "]==]), 0)"); }

    const fs::path m_started = fs::current_path();
    imlui::test::HeadlessFrame m_h;
};

} // namespace

TEST_F(AbsolutePathTest, IsFromTheFolderTheProgramStartedIn) {
    EXPECT_EQ(absolute("notes.txt"), utf8(m_started / "notes.txt"));
    EXPECT_EQ(absolute("a/./b/../c d.txt"), utf8(m_started / "a" / "c d.txt"));
    EXPECT_EQ(absolute("../x"), utf8(m_started.parent_path() / "x"));
    EXPECT_EQ(absolute("світ.txt"), utf8(m_started / fs::path{u8"світ.txt"}));
    // A file dialog may leave the process in another folder.
    fs::current_path(m_started.root_path());
    EXPECT_EQ(absolute("notes.txt"), utf8(m_started / "notes.txt"));
}

TEST_F(AbsolutePathTest, AFullPathStays) {
    const std::string full = utf8(m_started / "notes.txt");
    EXPECT_EQ(absolute(full), full);
#if defined(_WIN32)
    EXPECT_EQ(absolute(R"(\\server\share\a.txt)"), R"(\\server\share\a.txt)");
    EXPECT_EQ(absolute(R"(\a.txt)"), utf8(m_started.root_name()) + R"(\a.txt)");
    EXPECT_EQ(absolute("Q:/a/b.txt"), R"(Q:\a\b.txt)");
#endif
}

TEST_F(AbsolutePathTest, SomethingElseRaisesAtTheCaller) {
    for (const std::string wrong : {"", "''", "7", "'a\\0b'"}) {
        const std::string error = m_h.run("absolutePath(" + wrong + ")");
        EXPECT_TRUE(error.contains("absolutePath: a path expected")) << error;
        EXPECT_TRUE(error.starts_with("test:1:")) << error;
    }
}

TEST_F(AbsolutePathTest, AFileNameIsUtf8OnWindowsAndBytesElsewhere) {
#if defined(_WIN32)
    EXPECT_TRUE(m_h.run("absolutePath('\\xff')").contains("isn't UTF-8"));
#else
    EXPECT_EQ(m_h.run("error(absolutePath('\\xff'), 0)"), utf8(m_started) + "/\xff");
#endif
}
