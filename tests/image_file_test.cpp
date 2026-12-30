// Tests for the pictures an Image shows from a user's file (imlui.platform.file_address, ImageCache, Image): what tells
// an address from a resource name, a JPEG's orientation, the size a picture is kept at, files that are missing, broken
// or replaced. The pictures are made here, in a temporary folder.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.linked;
import imlui.image.decode;
import imlui.image.encode;
import imlui.image.image_cache;
import imlui.lua.errors;
import imlui.platform.file_address;
import imlui.resources.directory_mount;
import imlui.runtime.background;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.headless_frame;
import imlui.test.temp_dir;
import imlui.theme.dpi;
import imlui.ui.elements.image;

using namespace imlui;

namespace {

using Rgb = std::array<int, 3>;
constexpr Rgb red{220, 30, 30}, green{30, 200, 30}, blue{30, 30, 220}, white{240, 240, 240};

std::string text(const std::vector<std::byte>& bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

/// RGBA pixels whose quarters are red, green (at the top), blue and white (at the bottom).
std::vector<std::uint8_t> quarters(int width, int height) {
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const Rgb& c = y < height / 2 ? (x < width / 2 ? red : green) : (x < width / 2 ? blue : white);
            for (const int v : c)
                out.push_back(static_cast<std::uint8_t>(v));
            out.push_back(255);
        }
    return out;
}

/// How EXIF's `orientation` stores an upright `width` x `height` picture: where the upright pixel (x, y) lies.
std::pair<int, int> stored(int orientation, int x, int y, int width, int height) {
    const int right = width - 1 - x, below = height - 1 - y;
    switch (orientation) {
    case 2: return {right, y};
    case 3: return {right, below};
    case 4: return {x, below};
    case 5: return {y, x};
    case 6: return {y, right};
    case 7: return {below, right};
    case 8: return {below, x};
    default: return {x, y};
    }
}

/// An APP1 segment with EXIF data of one entry: the orientation.
std::string exif(int orientation, bool little) {
    const auto number = [&](std::uint32_t v, int bytes) {
        std::string out;
        for (int i = 0; i < bytes; ++i)
            out += static_cast<char>((v >> (8 * (little ? i : bytes - 1 - i))) & 0xFF);
        return out;
    };
    const std::string tiff = std::string{little ? "II" : "MM"} + number(42, 2) + number(8, 4) + number(1, 2) +
                             number(0x0112, 2) + number(3, 2) + number(1, 4) +
                             number(static_cast<std::uint32_t>(orientation), 2) + number(0, 2) + number(0, 4);
    const std::string body = std::string{"Exif\0\0", 6} + tiff;
    const std::size_t length = body.size() + 2;
    return std::string{"\xFF\xE1"} + static_cast<char>(length >> 8) + static_cast<char>(length & 0xFF) + body;
}

/// A JPEG whose upright picture is quarters(width, height), stored as `orientation` says.
std::string turnedJpeg(int orientation, int width, int height, bool little = true) {
    const auto upright = quarters(width, height);
    const bool sideways = orientation >= 5;
    const int storedWidth = sideways ? height : width;
    std::vector<std::uint8_t> pixels(upright.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto [sx, sy] = stored(orientation, x, y, width, height);
            std::copy_n(upright.begin() + static_cast<std::ptrdiff_t>(y * width + x) * 4, 4,
                        pixels.begin() + static_cast<std::ptrdiff_t>(sy * storedWidth + sx) * 4);
        }
    std::string jpeg = text(encodeJpeg(storedWidth, sideways ? width : height, pixels, 95));
    return jpeg.insert(2, exif(orientation, little)); // after SOI
}

std::string picturePng(int width, int height) { return text(encodePng(width, height, quarters(width, height))); }

DecodedImage decoded(const std::string& file, int reduction = 1) {
    return decodeImage(std::as_bytes(std::span{file}), {.reduction = reduction});
}

void expectQuarters(const DecodedImage& image, std::string_view what) {
    ASSERT_TRUE(image.ok()) << what << ": " << image.error;
    const auto near = [&](int x, int y, const Rgb& c, std::string_view where) {
        const auto i = static_cast<std::size_t>((y * image.width + x) * 4);
        for (std::size_t n = 0; n < 3; ++n)
            EXPECT_NEAR(image.rgba[i + n], c[n], 12) << what << ", " << where;
        EXPECT_EQ(image.rgba[i + 3], 255);
    };
    const int left = image.width / 8, top = image.height / 8;
    near(left, top, red, "top left");
    near(image.width - 1 - left, top, green, "top right");
    near(left, image.height - 1 - top, blue, "bottom left");
    near(image.width - 1 - left, image.height - 1 - top, white, "bottom right");
}

std::size_t countErrors(std::string_view part) {
    return static_cast<std::size_t>(
        std::ranges::count_if(luaui::errors(), [&](const auto& e) { return e.contains(part); }));
}

/// The address of `file` in `dir`, as a dialog gives it.
std::string addressOf(const test::TempDir& dir, std::string_view file) {
    const std::u8string path = (dir.path() / std::u8string{file.begin(), file.end()}).u8string();
    return {path.begin(), path.end()};
}

/// Holds both of the decode lane's workers until it goes.
class BusyDecoders {
public:
    BusyDecoders() {
        for (std::size_t i = 0; i < decodeThreadLimit; ++i)
            runInBackground(
                [state = m_state](const std::stop_token&) {
                    ++state->busy;
                    state->open.wait(false);
                },
                BackgroundLane::Decodes);
        while (m_state->busy < decodeThreadLimit)
            std::this_thread::yield();
    }
    ~BusyDecoders() { release(); }
    BusyDecoders(const BusyDecoders&) = delete;
    BusyDecoders& operator=(const BusyDecoders&) = delete;
    BusyDecoders(BusyDecoders&&) = delete;
    BusyDecoders& operator=(BusyDecoders&&) = delete;
    void release() {
        m_state->open = true;
        m_state->open.notify_all();
    }

private:
    struct State {
        std::atomic<std::size_t> busy = 0;
        std::atomic<bool> open = false;
    };
    std::shared_ptr<State> m_state = std::make_shared<State>();
};

class ImageFile : public ::testing::Test {
protected:
    ~ImageFile() override {
        clearPosted();
        clearFrameRequests();
    }

    ImageCache& cache() { return m_h.images(); }
    std::string address(std::string_view file) const { return addressOf(m_dir, file); }
    /// Runs `code` (which sets `root`), with `%s` the address of `file`, and renders two frames.
    void show(std::string_view code, std::string_view file) {
        std::string script{code};
        for (std::size_t at = 0; (at = script.find("%s", at)) != std::string::npos;)
            script.replace(at, 2, "[==[" + address(file) + "]==]");
        ASSERT_EQ(m_h.run(script), "");
        m_h.renderFrames("root", 2);
    }
    Image* image(std::string_view name = "img") { return m_h.instance<Image>(name); }
    /// A frame's worth of what the engine does around the decodes in the background.
    void settle() {
        ASSERT_TRUE(cache().waitForPending());
        runPosted();
        m_h.renderFrames("root", 2);
    }

    test::TempDir m_dir;
    test::HeadlessFrame m_h{{.builtins = true, .textureBackend = true}};
};

} // namespace

/// SDL takes a content:// address the app may not open for the file with descriptor 0, and closes that
/// (docs/architecture.md): imlui has none of the functions that open one so.
/// tests/features/video/content_address_test.cpp tries it, on Android.
TEST(FileAddress, OnlyContentFileOpensAContentAddress) {
    int files = 0;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator{std::filesystem::path{IMLUI_DOCS_DIR} / ".." / "src"}) {
        const auto ending = entry.path().extension();
        if (ending != ".cpp" && ending != ".cppm") continue;
        ++files;
        std::ifstream in{entry.path()};
        int number = 0;
        for (std::string line; std::getline(in, line);) {
            ++number;
            const std::string code = line.substr(0, line.find("//"));
            for (const char* opener : {"SDL_IOFromFile", "SDL_LoadFile", "SDL_SaveFile", "SDL_AsyncIOFromFile"})
                EXPECT_FALSE(code.contains(opener))
                    << entry.path() << ":" << number << ": platform::ContentFile instead";
        }
    }
    EXPECT_GT(files, 100);
}

TEST(FileAddress, IsToldFromAResourceName) {
    using namespace platform;
    for (const std::string_view path : {"/home/me/a.jpg", "C:/a.jpg", "c:\\a b.jpg", "\\\\server\\share\\a.jpg"}) {
        EXPECT_TRUE(isFullPath(path)) << path;
        EXPECT_TRUE(isFileAddress(path)) << path;
        EXPECT_FALSE(isContentAddress(path)) << path;
    }
    EXPECT_TRUE(isContentAddress("content://media/external/images/media/7"));
    EXPECT_TRUE(isFileAddress("content://media/external/images/media/7"));
    for (const std::string_view name : {"", "a.jpg", "img/a.jpg", "../a.jpg", "app:/a.jpg", "app:/C:/a.jpg",
                                        "content:/a.jpg", "C:a.jpg", "C:", "\\a.jpg"})
        EXPECT_FALSE(isFileAddress(name)) << name;
}

TEST(ImageOrientation, TurnsAJpegUpright) {
    for (int orientation = 1; orientation <= 8; ++orientation)
        for (const bool little : {true, false}) {
            const std::string what = std::format("orientation {}, {}", orientation, little ? "II" : "MM");
            const std::string file = turnedJpeg(orientation, 96, 64, little);
            const DecodedImage whole = decoded(file);
            EXPECT_EQ(std::pair(whole.width, whole.height), std::pair(96, 64)) << what;
            expectQuarters(whole, what);
            const DecodedImage small = decoded(file, 4);
            EXPECT_EQ(std::pair(small.width, small.height), std::pair(24, 16)) << what;
            EXPECT_EQ(std::pair(small.fullWidth, small.fullHeight), std::pair(96, 64)) << what;
            EXPECT_EQ(small.reduction, 4);
            EXPECT_EQ(small.rgba.size(), 24u * 16u * 4u);
            expectQuarters(small, what + ", reduced");
        }
}

TEST(ImageOrientation, IgnoresDamagedExifData) {
    const std::string good = turnedJpeg(6, 32, 16);
    const std::size_t tiff = 2 + 4 + 6;
    const auto width = [](const std::string& file) { return decoded(file).width; };
    ASSERT_EQ(width(good), 32);
    // As stored, lying on its side: 16 wide.
    std::string wrong = good;
    wrong[tiff] = 'X'; // neither byte order
    EXPECT_EQ(width(wrong), 16);
    wrong = good;
    wrong[tiff + 4] = wrong[tiff + 5] = wrong[tiff + 6] = wrong[tiff + 7] = '\xFF'; // the directory is outside
    EXPECT_EQ(width(wrong), 16);
    wrong = good;
    wrong[tiff + 8 + 2 + 8] = 9; // no such orientation
    EXPECT_EQ(width(wrong), 16);
    wrong = good;
    wrong[tiff + 8 + 2] = 0x13; // another tag, and a count that leads out of the segment
    wrong[tiff + 8] = '\xFF';
    EXPECT_EQ(width(wrong), 16);
}

TEST(ImageReduction, KeepsAPixelForEachShown) {
    EXPECT_EQ(imageReduction({}, 4000, 3000, 0), 1) << "its own size";
    EXPECT_EQ(imageReduction({.width = 96, .height = 96}, 4000, 3000, 0), 16) << "3000 / 32 is less than 96";
    EXPECT_EQ(imageReduction({.width = 500}, 4000, 3000, 0), 8) << "the height follows";
    EXPECT_EQ(imageReduction({.height = 3000}, 4000, 3000, 0), 1);
    EXPECT_EQ(imageReduction({.width = 8000}, 4000, 3000, 0), 1);
    EXPECT_EQ(imageReduction({.width = 160, .height = 160}, 10000, 1000, 0), 4) << "covered";
    EXPECT_EQ(imageReduction({.width = 160, .height = 160, .fit = true}, 10000, 1000, 0), 32) << "inside";
    EXPECT_EQ(imageReduction({}, 10000, 1000, 4096), 4) << "no longer than a texture";
    EXPECT_EQ(imageReduction({.width = 0.01f}, 1, 1, 0), 1);
}

TEST(ImageReduction, AveragesByTheAlpha) {
    // PNG keeps the alpha, encodePng() doesn't write it: a file of the test data, whose second row is half red and
    // clear.
    static DirectoryMount data{IMLUI_TEST_DATA_DIR};
    const auto bytes = data.read("rgba_4x2.png");
    ASSERT_TRUE(bytes);
    const DecodedImage whole = decodeImage(bytes->bytes());
    const DecodedImage small = decodeImage(bytes->bytes(), {.reduction = 2});
    ASSERT_TRUE(small.ok()) << small.error;
    ASSERT_EQ(std::pair(small.width, small.height), std::pair(2, 1));
    for (std::size_t block = 0; block < 2; ++block) {
        double alpha = 0;
        std::array<double, 3> color{};
        for (const std::size_t i : {block * 2, block * 2 + 1, 4 + block * 2, 5 + block * 2}) {
            alpha += whole.rgba[i * 4 + 3];
            for (std::size_t c = 0; c < 3; ++c)
                color[c] += whole.rgba[i * 4 + c] * double{1} * whole.rgba[i * 4 + 3];
        }
        for (std::size_t c = 0; c < 3; ++c)
            EXPECT_NEAR(small.rgba[block * 4 + c], alpha > 0 ? color[c] / alpha : 0, 1);
        EXPECT_NEAR(small.rgba[block * 4 + 3], alpha / 4, 1);
    }
}

TEST_F(ImageFile, IsShownFromItsFullPath) {
    m_dir.write("мої фото/a picture.png", picturePng(40, 20));
    show("root = Column { Image { id = 'img', source = %s } }", "мої фото/a picture.png");
    ASSERT_EQ(image()->status(), Image::Status::Ready) << (luaui::errors().empty() ? "" : luaui::errors().back());
    EXPECT_EQ(image()->implicitWidth(), 40);
    EXPECT_EQ(image()->implicitHeight(), 20);
    EXPECT_FLOAT_EQ(image()->lastSize().x, 40 * dpiScale());
    EXPECT_EQ(image()->resolvedSource(), address("мої фото/a picture.png"));
}

TEST_F(ImageFile, ANameThatLooksLikeAPathIsNotAFile) {
    m_dir.write("C/a.png", picturePng(8, 4));
    m_dir.write("a.png", picturePng(16, 4));
    m_h.resources().mount("content:/", std::make_shared<DirectoryMount>(m_dir.path()));
    EXPECT_EQ(cache().get("content:/C/a.png").width(), 8) << "one slash: a resource";
#if !defined(__ANDROID__) // the system is asked through Java, which a test program has none of
    EXPECT_FALSE(cache().get("content://C/a.png").ready());
    EXPECT_NE(cache().get("content://C/a.png").error(), "");
#endif
    EXPECT_FALSE(cache().get("a.png").ready()) << "relative to no file's folder";
    EXPECT_EQ(cache().get(address("a.png")).width(), 16);
    EXPECT_TRUE(cache().contains(address("a.png")));
}

TEST_F(ImageFile, ALargePictureIsKeptAtAboutItsShownSize) {
    m_dir.write("photo.jpg", turnedJpeg(6, 2000, 1500));
    show(R"(size = state { w = 96 }
            root = Column { Image { id = "img", source = %s, height = 96, width = function() return size.w end,
                                    fillMode = "crop" } })",
         "photo.jpg");
    ASSERT_EQ(image()->status(), Image::Status::Ready);
    EXPECT_EQ(image()->implicitWidth(), 2000) << "the file's size, upright";
    EXPECT_EQ(image()->implicitHeight(), 1500);
    const float side = 96 * dpiScale();
    const ImageCache::Image& kept = cache().get(address("photo.jpg"), {.width = side, .height = side});
    EXPECT_EQ(kept.reduction(), imageReduction({.width = side, .height = side}, 2000, 1500, 0));
    EXPECT_GE(1500 / kept.reduction(), side);
    EXPECT_LE(cache().bytes(), static_cast<std::size_t>(side * side * 4 * 4 * 1.4f)) << "less than twice each side";
    EXPECT_EQ(cache().decodeCount(), 1u);

    // Shown larger: the small one stays until the larger is there.
    ASSERT_EQ(m_h.run("size.w = 700"), "");
    m_h.renderFrame("root");
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    m_h.renderFrames("root", 2);
    EXPECT_EQ(kept.reduction(), imageReduction({.width = 700 * dpiScale(), .height = side}, 2000, 1500, 0));
    EXPECT_EQ(image()->implicitWidth(), 2000);
    EXPECT_EQ(cache().decodeCount(), 2u);
    const std::size_t large = cache().bytes();

    // Shown small again: kept for the idle time, then as small as before.
    ASSERT_EQ(m_h.run("size.w = 96"), "");
    m_h.renderFrames("root", 5);
    EXPECT_EQ(cache().bytes(), large);
    EXPECT_EQ(cache().decodeCount(), 2u);
    m_h.advanceTime(ImageCache::defaultIdleSeconds + 1);
    m_h.renderFrames("root", 3);
    EXPECT_LT(cache().bytes(), large);
    EXPECT_EQ(cache().decodeCount(), 3u);
    m_h.renderFrames("root", 5);
    EXPECT_EQ(cache().decodeCount(), 3u) << "and stays";
}

TEST_F(ImageFile, TheLargestOfSeveralPlacesCounts) {
    m_dir.write("photo.png", picturePng(1600, 1200));
    show(R"(root = Row { Image { source = %s, width = 50 }, Image { source = %s, width = 400 },
                         Image { source = %s, width = 50 } })",
         "photo.png");
    m_h.renderFrames("root", 3);
    const std::size_t decodes = cache().decodeCount();
    EXPECT_EQ(decodes, 2u) << "for the first, and for the larger";
    m_h.advanceTime(ImageCache::defaultIdleSeconds * 2);
    m_h.renderFrames("root", 5);
    EXPECT_EQ(cache().decodeCount(), decodes) << "the small ones don't make it smaller";
}

TEST_F(ImageFile, ALongerSideThanTheDevicesIsMadeSmaller) {
    m_dir.write("wide.png", picturePng(5000, 40));
    cache().setMaxTextureSize([] { return 2048; });
    show("root = Column { Image { id = 'img', source = %s } }", "wide.png");
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    EXPECT_EQ(image()->implicitWidth(), 5000);
    EXPECT_EQ(cache().get(address("wide.png")).reduction(), 4);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(cache().decodeCount(), 1u) << "nothing larger to be had";
}

TEST_F(ImageFile, ReportsWhatCantBeShownOnce) {
    m_dir.write("text.jpg", "not a picture, though it says so");
    m_dir.write("empty.png", "");
    m_dir.write("cut.png", picturePng(64, 64).substr(0, 60));
    const std::string jpeg = turnedJpeg(1, 256, 256);
    m_dir.write("cut.jpg", jpeg.substr(0, jpeg.size() * 3 / 4));
    m_dir.write("folder/a.txt", "");
    const std::vector<std::pair<std::string, std::string>> cases{{"none.jpg", "not found"},
                                                                 {"text.jpg", "not a PNG or JPEG image"},
                                                                 {"empty.png", "not a PNG or JPEG image"},
                                                                 {"cut.png", "not a PNG or JPEG image"},
                                                                 {"cut.jpg", "not a PNG or JPEG image"},
                                                                 {"folder", "it is a folder"}};
    for (const auto& [file, why] : cases) {
        luaui::clearErrors();
        show("root = Column { Image { id = 'img', source = %s } }", file);
        m_h.renderFrames("root", 5);
        EXPECT_EQ(image()->status(), Image::Status::Error) << file;
        EXPECT_EQ(countErrors(address(file)), 1u) << file;
        EXPECT_EQ(countErrors(why), 1u) << file << ": " << (luaui::errors().empty() ? "" : luaui::errors().back());
    }
    EXPECT_EQ(cache().decodeCount(), cases.size()) << "each tried once";
}

// The user's own doing, so the app's to handle: a file deleted before it was shown, and one while it is.
TEST_F(ImageFile, AFileThatIsGoneIsTheScriptsToHandle) {
    show("s = state { file = %s } seen = {}\n"
         "root = Column { Image { id = 'img', source = function() return s.file end,\n"
         "    onError = function(_, message) seen[#seen + 1] = message; s.file = '' end } }",
         "deleted.png");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(image()->status(), Image::Status::None);
    m_dir.write("last.png", picturePng(40, 20));
    ASSERT_EQ(m_h.run("s.file = [==[" + address("last.png") + "]==]"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    std::filesystem::remove(m_dir.path() / "last.png");
    ASSERT_EQ(m_h.run("img:reload()"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(image()->status(), Image::Status::None);
    EXPECT_EQ(m_h.run("assert(#seen == 2, #seen)\n"
                      "assert(seen[1]:find('deleted.png', 1, true) and seen[1]:find('not found', 1, true), seen[1])\n"
                      "assert(seen[2]:find('last.png', 1, true), seen[2])"),
              "");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(ImageFile, OnlyTheStartOfAnotherFileIsRead) {
    m_dir.write("large.bin", std::string(3 << 20, 'x'));
    using Outcome = platform::AddressedFile::Outcome;
    const auto read =
        platform::readFileAddress(address("large.bin"), {}, std::size_t{1} << 30, [](std::span<const std::byte> start) {
            return start.size() == 64 ? "no" : "not its start";
        });
    EXPECT_EQ(read.outcome, Outcome::Refused);
    EXPECT_EQ(read.problem, "no");
    const auto any = [](std::span<const std::byte>) -> const char* { return nullptr; };
    const auto tooLarge = platform::readFileAddress(address("large.bin"), {}, std::size_t{1} << 20, any);
    EXPECT_EQ(tooLarge.outcome, Outcome::Refused);
    EXPECT_EQ(tooLarge.problem, "the file is too large");
    const auto whole = platform::readFileAddress(address("large.bin"), {}, std::size_t{4} << 20, any);
    EXPECT_EQ(whole.outcome, Outcome::Read);
    EXPECT_EQ(whole.bytes.size(), std::size_t{3} << 20);
    const auto again = platform::readFileAddress(address("large.bin"), whole.stamp, std::size_t{4} << 20, any);
    EXPECT_EQ(again.outcome, Outcome::Unchanged);
    EXPECT_TRUE(again.bytes.empty());
    m_dir.write("64.bin", std::string(64, 'x'));
    EXPECT_EQ(platform::readFileAddress(address("64.bin"), {}, 100, any).bytes.size(), 64u);
    m_dir.write("empty.bin", "");
    EXPECT_EQ(platform::readFileAddress(address("empty.bin"), {}, 100, any).bytes.size(), 0u);
    EXPECT_EQ(platform::readFileAddress(address("none.bin"), {}, 100, any).outcome, Outcome::Missing);
}

TEST_F(ImageFile, IsReadAgainByReload) {
    m_dir.write("last.png", picturePng(40, 20));
    show("root = Column { Image { id = 'img', source = %s } }", "last.png");
    EXPECT_EQ(image()->implicitWidth(), 40);
    m_dir.write("last.png", picturePng(60, 20));
    m_h.renderFrames("root", 3);
    EXPECT_EQ(image()->implicitWidth(), 40) << "nothing watches it";
    EXPECT_EQ(cache().refresh(), 0u) << "hot reload doesn't, either";
    ASSERT_EQ(m_h.run("img:reload()"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    EXPECT_EQ(image()->implicitWidth(), 60);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(cache().decodeCount(), 2u) << "once";
    EXPECT_EQ(cache().bytes(), 60u * 20u * 4u);

    // Gone: said then, and there again.
    m_dir.remove("last.png");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    ASSERT_EQ(m_h.run("img:reload()"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(image()->status(), Image::Status::Error);
    EXPECT_EQ(cache().bytes(), 0u);
    EXPECT_EQ(cache().failureCount(), 1u);
    m_dir.write("last.png", picturePng(80, 20));
    ASSERT_EQ(m_h.run("img:reload()"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    EXPECT_EQ(image()->implicitWidth(), 80);
    EXPECT_EQ(cache().failureCount(), 0u);
}

TEST_F(ImageFile, IsReadAgainWhenAnImageStartsToShowItChanged) {
    m_dir.write("last.png", picturePng(40, 20));
    show("s = state { file = %s }\n"
         "root = Column { Image { id = 'img', source = function() return s.file end },\n"
         "                Image { id = 'kept', source = %s } }",
         "last.png");
    EXPECT_EQ(cache().decodeCount(), 1u);
    // Unchanged: looked at, not decoded.
    ASSERT_EQ(m_h.run("file = s.file; s.file = ''"), "");
    m_h.renderFrame("root");
    ASSERT_EQ(m_h.run("s.file = file"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(cache().decodeCount(), 1u);
    // Replaced meanwhile: every Image of it shows the new one.
    ASSERT_EQ(m_h.run("s.file = ''"), "");
    m_h.renderFrame("root");
    m_dir.write("last.png", picturePng(60, 20));
    ASSERT_EQ(m_h.run("s.file = file"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(cache().decodeCount(), 2u);
    EXPECT_EQ(image()->implicitWidth(), 60);
    EXPECT_EQ(image("kept")->implicitWidth(), 60);
}

TEST_F(ImageFile, AFailedOneIsTriedAgainWhenItIsSetAgain) {
    show("s = state { file = %s }\n"
         "root = Column { Image { id = 'img', source = function() return s.file end } }",
         "late.png");
    EXPECT_EQ(image()->status(), Image::Status::Error);
    m_dir.write("late.png", picturePng(40, 20));
    m_h.renderFrames("root", 3);
    EXPECT_EQ(image()->status(), Image::Status::Error);
    ASSERT_EQ(m_h.run("file = s.file; s.file = ''"), "");
    m_h.renderFrame("root");
    ASSERT_EQ(m_h.run("s.file = file"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(image()->status(), Image::Status::Ready);
}

TEST_F(ImageFile, LoadsWithoutHoldingUpAFrame) {
    m_dir.write("photo.jpg", turnedJpeg(8, 640, 480));
    cache().setAsync(true);
    {
        BusyDecoders busy;
        show("root = Column { Image { id = 'img', source = %s, width = 80 } }", "photo.jpg");
        EXPECT_EQ(image()->status(), Image::Status::Loading);
        EXPECT_TRUE(luaui::errors().empty());
    }
    settle();
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    EXPECT_EQ(image()->implicitWidth(), 640);
    // What is there stays while the file is read again.
    m_dir.write("photo.jpg", turnedJpeg(1, 320, 200));
    {
        BusyDecoders busy;
        ASSERT_EQ(m_h.run("img:reload()"), "");
        m_h.renderFrames("root", 3);
        EXPECT_EQ(image()->status(), Image::Status::Ready);
        EXPECT_EQ(image()->implicitWidth(), 640);
    }
    settle();
    EXPECT_EQ(image()->implicitWidth(), 320);
    EXPECT_EQ(cache().pendingCount(), 0u);
}

TEST_F(ImageFile, IsEvictedAndComesBack) {
    m_dir.write("photo.png", picturePng(400, 300));
    const std::string file = address("photo.png");
    show("s = state { on = true }\n"
         "root = Column { Image { id = 'img', source = %s, width = 100, visible = function() return s.on end } }",
         "photo.png");
    EXPECT_TRUE(cache().contains(file));
    ASSERT_EQ(m_h.run("s.on = false"), "");
    m_h.renderFrame("root");
    m_h.advanceTime(ImageCache::defaultIdleSeconds + 1);
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(cache().contains(file));
    EXPECT_EQ(cache().bytes(), 0u);
    ASSERT_EQ(m_h.run("s.on = true"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(image()->status(), Image::Status::Ready);
}

// Replaced over and over, larger and smaller, in the atlas and out of it: nothing piles up.
TEST_F(ImageFile, ReloadingLeavesNothingBehind) {
    std::string many;
    for (int i = 0; i < 20; ++i) {
        const std::string name = std::format("icon{}.png", i);
        m_dir.write(name, picturePng(20 + i, 20));
        many += std::format("Image {{ source = [==[{}]==] }},", address(name));
    }
    m_dir.write("last.png", picturePng(30, 30));
    show("root = Row { Image { id = 'img', source = %s }, " + many + " }", "last.png");
    m_h.renderFrames("root", 3);
    const std::size_t textures = cache().textureCount();
    const std::size_t bytes = cache().bytes();
    for (int i = 0; i < 12; ++i) {
        const int side = i % 2 == 0 ? 200 : 30;
        m_dir.write("last.png", picturePng(side, 30));
        ASSERT_EQ(m_h.run("img:reload()"), "");
        m_h.renderFrames("root", 6);
        ASSERT_EQ(image()->implicitWidth(), side);
    }
    EXPECT_EQ(cache().bytes(), bytes);
    EXPECT_LE(cache().textureCount(), textures + 1);
    EXPECT_EQ(cache().names().size(), 21u);
}
