// Snapshots (imlui.testing.snapshots, t:snapshot's side) and its PNG files (imlui.testing.png) in folders whose names
// the ANSI code page of Windows lacks. What t:snapshot compares and reports: tests/ui_app.
#include <gtest/gtest.h>

import std;

import imlui.testing.png;
import imlui.testing.rasterizer;
import imlui.testing.snapshots;
import imlui.test.temp_dir;

namespace uitest = imlui::testing; // `testing` alone is gtest's
namespace fs = std::filesystem;

namespace {

uitest::RasterImage pixel(std::uint8_t red) { return {.width = 1, .height = 1, .rgba = {red, 0, 0, 255}}; }

/// What t:snapshot "label" of the test `testFile`::a says about the frame `image`.
std::string check(const fs::path& folder, const std::string& testFile, uitest::RasterImage image, bool update) {
    uitest::Snapshots snapshots{{.goldenDir = folder / "golden",
                                 .outputDir = folder / "output",
                                 .update = update,
                                 .testFile = testFile,
                                 .testName = "a",
                                 .taken = std::make_shared<uitest::Snapshots::Taken>()}};
    snapshots.capture();
    snapshots.captured(std::move(image));
    return snapshots.check("label", 0, 0, -1, -1, 0, 0);
}

} // namespace

TEST(Snapshots, TakesAnyFolderAndFileName) {
    const imlui::test::TempDir dir;
    const fs::path folder = dir.path() / fs::path{u8"日本 café ☃"};
    const std::string testFile = "übung_日本_test.lua";
    const auto has = [](const std::string& message, std::string_view part) { return message.contains(part); };

    std::string message = check(folder, testFile, pixel(10), false);
    EXPECT_TRUE(has(message, "日本 café ☃/golden/übung_日本_test/a-label.png")) << message;
    EXPECT_EQ(check(folder, testFile, pixel(10), true), "");
    EXPECT_TRUE(fs::exists(folder / "golden" / fs::path{u8"übung_日本_test"} / "a-label.png"));
    EXPECT_EQ(check(folder, testFile, pixel(10), false), "");
    message = check(folder, testFile, pixel(200), false);
    EXPECT_TRUE(has(message, "日本 café ☃/output/übung_日本_test/a-label.diff.png")) << message;

    // A file that can't be written: the message names it.
    fs::create_directory(folder / "taken.png");
    EXPECT_TRUE(has(uitest::writePng(folder / "taken.png", pixel(0)), "日本 café ☃/taken.png"));
}
