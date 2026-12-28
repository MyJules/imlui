// Which format of a camera a wish means, how a device lists them, and which device a name means
// (imlui.features.camera.formats).
#include <gtest/gtest.h>

import std;

import imlui.features.camera.backend;
import imlui.features.camera.formats;

using namespace imlui::camera;

namespace {

/// A webcam's: large pictures only slowly.
const std::vector<Format> webcam{{.width = 320, .height = 240, .frameRate = 30},
                                 {.width = 640, .height = 480, .frameRate = 15},
                                 {.width = 640, .height = 480, .frameRate = 30},
                                 {.width = 1280, .height = 720, .frameRate = 7.5},
                                 {.width = 1920, .height = 1080, .frameRate = 5}};

Format chosen(const std::vector<Format>& formats, const Wish& wish) {
    const auto at = chooseFormat(formats, wish);
    return at ? formats[*at] : Format{};
}

} // namespace

TEST(CameraFormats, ByItselfASmoothRateComesBeforeASize) {
    EXPECT_EQ(chosen(webcam, {}), (Format{640, 480, 30}));
    std::vector<Format> better = webcam;
    better.push_back({1280, 720, 30});
    better.push_back({1280, 720, 60});
    better.push_back({1920, 1080, 30});
    EXPECT_EQ(chosen(better, {}), (Format{1280, 720, 30}));
    EXPECT_EQ(chosen({{640, 480, 10}, {1280, 720, 10}}, {}), (Format{1280, 720, 10})); // none is smooth
    EXPECT_EQ(chosen({{1280, 720, 23.976}, {320, 240, 30}}, {}), (Format{1280, 720, 23.976}));
}

TEST(CameraFormats, ASizeAskedForComesBeforeTheRate) {
    EXPECT_EQ(chosen(webcam, {.width = 1920, .height = 1080}), (Format{1920, 1080, 5}));
    EXPECT_EQ(chosen(webcam, {.width = 1300, .height = 700}), (Format{1280, 720, 7.5}));
    EXPECT_EQ(chosen(webcam, {.width = 640, .height = 480}), (Format{640, 480, 30}));
    EXPECT_EQ(chosen(webcam, {.width = 640, .height = 480, .frameRate = 12}), (Format{640, 480, 15}));
    EXPECT_EQ(chosen(webcam, {.width = 100000, .height = 100000}), (Format{1920, 1080, 5}));
    EXPECT_EQ(chosen(webcam, {.width = 1920}), (Format{640, 480, 30})); // half a size is none
}

TEST(CameraFormats, ARateAskedForAloneChoosesAmongTheSizesThatReachIt) {
    EXPECT_EQ(chosen(webcam, {.frameRate = 7}), (Format{1280, 720, 7.5}));
    EXPECT_EQ(chosen(webcam, {.frameRate = 60}), (Format{1280, 720, 7.5})); // none does: the usual size
    EXPECT_EQ(chosen(webcam, {.frameRate = 15}), (Format{640, 480, 15}));
}

TEST(CameraFormats, WithoutAnyThereIsNone) {
    EXPECT_FALSE(chooseFormat({}, {}));
    const std::vector<Format> broken{{0, 480, 30}, {640, 0, 30}};
    EXPECT_FALSE(chooseFormat(broken, {}));
}

TEST(CameraFormats, AreListedOnceBySizeThenRate) {
    EXPECT_EQ(listed({{1280, 720, 30}, {640, 480, 30}, {640, 480, 29.97002997}, {1280, 720, 30}}),
              (std::vector<Format>{{640, 480, 29.97}, {640, 480, 30}, {1280, 720, 30}}));
}

TEST(CameraDevices, AreFoundByWhereTheyLookOrTheirId) {
    const std::vector<Device> phone{
        {.id = "0", .facing = Facing::Back}, {.id = "1", .facing = Facing::Front}, {.id = "2", .facing = Facing::Back}};
    const auto idOf = [](const std::vector<Device>& all, std::string_view wanted) {
        const Device* const device = chooseDevice(all, wanted);
        return device ? device->id : "none";
    };
    EXPECT_EQ(idOf(phone, "default"), "0");
    EXPECT_EQ(idOf(phone, "front"), "1");
    EXPECT_EQ(idOf(phone, "back"), "0");
    EXPECT_EQ(idOf(phone, "2"), "2");
    EXPECT_EQ(idOf(phone, "3"), "none");
    // A desktop's look anywhere; a phone without a front camera has none.
    EXPECT_EQ(idOf({{.id = "usb"}}, "front"), "usb");
    EXPECT_EQ(idOf({{.id = "usb"}}, "back"), "usb");
    EXPECT_EQ(idOf({{.id = "0", .facing = Facing::Back}}, "front"), "none");
    EXPECT_EQ(idOf({}, "default"), "none");
}

TEST(CameraFormats, TheCameraThatIsOnIsKept) {
    const std::vector<Device> phone{{.id = "0", .facing = Facing::Back}, {.id = "1", .facing = Facing::Front}};
    const auto kept = [](const std::vector<Device>& all, std::string_view wanted, std::string_view current) {
        const Device* const device = keepDevice(all, wanted, current);
        return device ? device->id : "none";
    };
    EXPECT_EQ(kept(phone, "default", "1"), "1");
    EXPECT_EQ(kept(phone, "default", "2"), "0"); // it is gone
    EXPECT_EQ(kept({}, "default", "1"), "none");
    EXPECT_EQ(kept(phone, "front", "1"), "1");
    EXPECT_EQ(kept(phone, "back", "1"), "0"); // it looks the other way, as is known by now
    // Nothing better, or nothing known: it stays.
    EXPECT_EQ(kept({{.id = "1", .facing = Facing::Front}, {.id = "usb"}}, "back", "1"), "1");
    EXPECT_EQ(kept({{.id = "0", .facing = Facing::Back}, {.id = "usb"}}, "back", "usb"), "usb");
}
