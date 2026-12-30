// Tests for the pictures taken (imlui.features.video.picture, picture_store): the turn, the stretch, the files, the
// name they have for an Image.
#include <gtest/gtest.h>

import std;

import imlui.features.video.exif;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.picture_store;
import imlui.image.decode;
import imlui.resources.mount;
import imlui.test.exif;
import imlui.test.temp_dir;

using namespace imlui;
using namespace imlui::video;

namespace {

/// Grays, one byte each, as a shown picture.
ShownPicture shownGrays(int width, int height, const std::vector<int>& grays) {
    ShownPicture shown{.width = width, .height = height, .shownWidth = width, .shownHeight = height};
    for (const int gray : grays)
        for (const int c : {gray, gray, gray, 7}) shown.pixels.push_back(static_cast<std::uint8_t>(c)); // no alpha
    return shown;
}
std::vector<int> graysOf(std::span<const std::uint8_t> rgba) {
    std::vector<int> out;
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        EXPECT_EQ(rgba[i + 3], 255);
        out.push_back(rgba[i]);
    }
    return out;
}

/// A picture whose every pixel is another.
Picture manyColors(int width, int height) {
    Picture picture{.width = width, .height = height};
    for (int i = 0; i < width * height; ++i)
        for (const int c : {i, i >> 8, i * 7, 255}) picture.pixels.push_back(static_cast<std::uint8_t>(c));
    return picture;
}

std::string bytesOf(const Picture& picture, PictureFormat format) {
    const std::vector<std::byte> bytes = encodedPicture(picture, format);
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()}; // NOLINT: bytes
}

/// A moment in UTC.
std::chrono::system_clock::time_point moment(std::chrono::sys_days day, std::chrono::milliseconds time) {
    return day + time;
}

} // namespace

TEST(PictureTest, IsTurnedUpright) {
    const std::vector<int> stored{1, 2, 3, 4, 5, 6}; // 3 x 2
    struct Turned {
        Rotation rotation;
        int width;
        std::vector<int> grays;
    };
    for (const Turned& t : {Turned{Rotation::None, 3, {1, 2, 3, 4, 5, 6}},
                            Turned{Rotation::Clockwise90, 2, {4, 1, 5, 2, 6, 3}},
                            Turned{Rotation::Clockwise180, 3, {6, 5, 4, 3, 2, 1}},
                            Turned{Rotation::Clockwise270, 2, {3, 6, 2, 5, 1, 4}}}) {
        ShownPicture shown = shownGrays(3, 2, stored);
        shown.rotation = t.rotation;
        const Picture made = makePicture(std::move(shown));
        EXPECT_EQ(made.width, t.width);
        EXPECT_EQ(made.height, 6 / t.width);
        EXPECT_EQ(graysOf(made.pixels), t.grays) << static_cast<int>(t.rotation);
    }
}

TEST(PictureTest, IsMirroredOnceItIsUpright) {
    struct Turned {
        Rotation rotation;
        std::vector<int> grays;
    };
    for (const Turned& t : {Turned{Rotation::None, {3, 2, 1, 6, 5, 4}}, Turned{Rotation::Clockwise90, {1, 4, 2, 5, 3, 6}},
                            Turned{Rotation::Clockwise180, {4, 5, 6, 1, 2, 3}},
                            Turned{Rotation::Clockwise270, {6, 3, 5, 2, 4, 1}}}) {
        ShownPicture shown = shownGrays(3, 2, {1, 2, 3, 4, 5, 6});
        shown.rotation = t.rotation;
        shown.mirrored = true;
        EXPECT_EQ(graysOf(makePicture(std::move(shown)).pixels), t.grays) << static_cast<int>(t.rotation);
    }
}

// As large as a camera's: no pixel is mixed with the one next to it.
TEST(PictureTest, AMirroredPictureKeepsItsPixels) {
    const Picture picture = manyColors(1921, 7);
    const auto mirrored = [](std::vector<std::uint8_t> pixels) {
        return makePicture({.width = 1921, .height = 7, .pixels = std::move(pixels), .shownWidth = 1921,
                            .shownHeight = 7, .mirrored = true}).pixels;
    };
    EXPECT_TRUE(mirrored(mirrored(picture.pixels)) == picture.pixels);
}

TEST(PictureTest, IsAsWideAsItIsShown) {
    ShownPicture shown = shownGrays(2, 2, {0, 100, 200, 40});
    shown.shownWidth = 4;
    EXPECT_EQ(graysOf(makePicture(shown).pixels), (std::vector{0, 25, 75, 100, 200, 160, 80, 40})); // as a texture is read
    shown.rotation = Rotation::Clockwise90;
    const Picture turned = makePicture(shown);
    EXPECT_EQ(turned.width, 2);
    EXPECT_EQ(turned.height, 4);
    EXPECT_EQ(graysOf(turned.pixels), (std::vector{200, 0, 160, 25, 80, 75, 40, 100}));
    shown.pixels.pop_back();
    EXPECT_THROW((void)makePicture(shown), std::runtime_error);
}

TEST(PictureTest, ItsFilesHaveItsPixels) {
    const Picture picture = manyColors(301, 97); // more than one of deflate's blocks
    for (const std::vector<std::byte>& png : {plainPng(picture), encodedPicture(picture, PictureFormat::Png)}) {
        const DecodedImage read = decodeImage(png);
        ASSERT_TRUE(read.ok()) << read.error;
        EXPECT_EQ(read.width, 301);
        EXPECT_EQ(read.height, 97);
        EXPECT_TRUE(std::ranges::equal(read.rgba, picture.pixels));
    }
    const Picture gray = makePicture(shownGrays(16, 8, std::vector<int>(128, 90)));
    const DecodedImage jpeg = decodeImage(encodedPicture(gray, PictureFormat::Jpeg));
    ASSERT_TRUE(jpeg.ok()) << jpeg.error;
    EXPECT_EQ(jpeg.width, 16);
    EXPECT_EQ(jpeg.height, 8);
    for (const int g : graysOf(jpeg.rgba)) EXPECT_NEAR(g, 90, 2);
}

// Read by code of the test's own (imlui.test.exif), as every tag there is: nothing else is in the file.
TEST(PictureTest, APhotosFileSaysWhenItWasTaken) {
    using namespace std::chrono_literals;
    using Tags = test::ExifTags;
    Picture photo = manyColors(40, 30);
    photo.takenAt = moment(2026y / 12 / 30, 23h + 5min + 9s + 42ms);
    for (const auto format : {PictureFormat::Jpeg, PictureFormat::Png}) {
        const auto tags = test::readExif(bytesOf(photo, format));
        ASSERT_TRUE(tags);
        EXPECT_EQ(test::takenTime(*tags), *photo.takenAt);
        const auto keys = *tags | std::views::keys;
        EXPECT_EQ((std::vector<int>{keys.begin(), keys.end()}),
                  (std::vector{0x0112, 0x0132, 0x9000, 0x9003, 0x9010, 0x9011, 0x9290, 0x9291}));
        EXPECT_EQ(tags->at(0x0112), Tags::mapped_type{1U}); // upright
        EXPECT_EQ(tags->at(0x0132), tags->at(0x9003));

        // imlui's own reader takes it, and the pixels are those of a picture without.
        const DecodedImage read = decodeImage(encodedPicture(photo, format));
        ASSERT_TRUE(read.ok()) << read.error;
        Picture still = photo;
        still.takenAt.reset();
        const DecodedImage plain = decodeImage(encodedPicture(still, format));
        EXPECT_EQ(std::pair(read.width, read.height), std::pair(40, 30));
        EXPECT_TRUE(std::ranges::equal(read.rgba, plain.rgba));
        EXPECT_FALSE(test::readExif(bytesOf(still, format))) << "no photo: no date is made up";
    }
}

TEST(PictureTest, APhotosTimeIsTheLocalOne) {
    using namespace std::chrono_literals;
    const auto tags = [](std::chrono::system_clock::time_point taken, std::chrono::minutes offset) {
        const std::string tiff = exifData(taken, offset);
        // As a JPEG has it.
        const std::string body = std::string{"Exif\0\0", 6} + tiff;
        return test::readExif(std::string{"\xFF\xD8\xFF\xE1"} + static_cast<char>((body.size() + 2) >> 8) +
                              static_cast<char>((body.size() + 2) & 0xFF) + body + "\xFF\xDA")
            .value();
    };
    struct Zone {
        std::chrono::minutes offset;
        std::string when;
        std::string zone;
    };
    const auto taken = moment(2026y / 12 / 31, 22h + 30min + 5s + 7ms);
    for (const Zone& z : {Zone{0min, "2026:12:31 22:30:05", "+00:00"}, Zone{120min, "2027:01:01 00:30:05", "+02:00"},
                          Zone{-210min, "2026:12:31 19:00:05", "-03:30"}, Zone{-30min, "2026:12:31 22:00:05", "-00:30"}}) {
        const test::ExifTags read = tags(taken, z.offset);
        EXPECT_EQ(std::get<std::string>(read.at(0x9003)), z.when);
        EXPECT_EQ(std::get<std::string>(read.at(0x9011)), z.zone);
        EXPECT_EQ(std::get<std::string>(read.at(0x9291)), "007");
        EXPECT_EQ(test::takenTime(read), taken);
    }
    EXPECT_EQ(exifData(moment(std::chrono::year{10000} / 1 / 1, 0h), 0min), "") << "no year EXIF can say";
}

TEST(PictureTest, KeepsWhenItWasTaken) {
    ShownPicture shown = shownGrays(3, 2, {1, 2, 3, 4, 5, 6});
    EXPECT_FALSE(makePicture(shown).takenAt);
    shown.takenAt = moment(std::chrono::year{2026} / 12 / 30, std::chrono::hours{4});
    EXPECT_EQ(makePicture(shown).takenAt, shown.takenAt);
    shown.rotation = Rotation::Clockwise90;
    EXPECT_EQ(makePicture(shown).takenAt, shown.takenAt);
}

TEST(PictureTest, IsSavedByItsName) {
    EXPECT_EQ(pictureFormatOf("C:/a.b/shot.PNG"), PictureFormat::Png);
    EXPECT_EQ(pictureFormatOf("shot.jpg"), PictureFormat::Jpeg);
    EXPECT_EQ(pictureFormatOf("shot.JPeg"), PictureFormat::Jpeg);
    for (const char* other : {"", "shot", "shot.gif", "a.png/shot", "png"}) EXPECT_FALSE(pictureFormatOf(other)) << other;

    const test::TempDir dir;
    const Picture picture = manyColors(5, 4);
    const std::u8string folder = dir.path().generic_u8string();
    const std::string path = std::string{folder.begin(), folder.end()} + "/\xD0\x96.png";
    savePicture(picture, path);
    savePicture(picture, path); // in place of itself
    EXPECT_EQ(std::ranges::distance(std::filesystem::directory_iterator{dir.path()}), 1);
    EXPECT_GT(std::filesystem::file_size(dir.path() / u8"\u0416.png"), 40U);
    EXPECT_THROW(savePicture(picture, path + "/a.png"), std::runtime_error);
    EXPECT_THROW(savePicture(picture, path + ".txt"), std::runtime_error);
}

TEST(PictureTest, HasANameWhileItIsHeld) {
    const auto mount = pictureMount();
    const std::size_t before = heldPictureBytes();
    auto held = holdPicture(manyColors(3, 2));
    auto other = holdPicture(manyColors(1, 1));
    const std::string name = pictureName(held->number);
    ASSERT_TRUE(name.starts_with(pictureFolder));
    EXPECT_NE(name, pictureName(other->number));
    const std::string file = name.substr(pictureFolder.size());
    EXPECT_EQ(heldPictureBytes(), before + 28);
    EXPECT_TRUE(mount->exists(file));
    EXPECT_TRUE(std::ranges::contains(mount->list(""), file));
    const auto read = mount->read(file);
    ASSERT_TRUE(read);
    held.reset();
    EXPECT_FALSE(mount->exists(file));
    EXPECT_FALSE(mount->read(file));
    EXPECT_EQ(heldPictureBytes(), before + 4);
    EXPECT_EQ(decodeImage(read->bytes()).width, 3) << "what was read stays";
    EXPECT_FALSE(mount->exists("nothing.png"));
    EXPECT_TRUE(mount->exists(""));
}
