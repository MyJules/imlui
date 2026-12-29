// Tests for images: decoding (imlui.image.decode), sizes and fill modes (imlui.image.fill_mode), the ImageCache
// (hits, misses, errors, reloading changed files, textures, the byte budget) and the Image element through the headless
// harness, with `app:/` on tests/data or on a temporary folder.
#include <gtest/gtest.h>

// Under AddressSanitizer (the clang-asan presets) the process's memory says nothing about the heap: freed blocks wait
// in ASan's quarantine (up to 256 MiB) and every allocation has shadow memory, so the byte measurements are skipped.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define IMLUI_TEST_ASAN 1
#endif
#endif
#ifndef IMLUI_TEST_ASAN
#define IMLUI_TEST_ASAN 0
#endif
// glibc's malloc keeps big freed blocks too: it maps a block above its mmap threshold on its own, but freeing one raises
// the threshold to its size, so the next ones of that size come from its heap, which keeps them when they're freed. The
// private bytes (Linux: the resident anonymous memory) then say nothing about what the image cache released.
// (__GLIBC__ comes with gtest.h's C headers.)
#if defined(__GLIBC__)
#define IMLUI_TEST_HEAP_KEEPS_FREED 1
#else
#define IMLUI_TEST_HEAP_KEEPS_FREED 0
#endif

import std;

import imgui;
import imlui.image.decode;
import imlui.image.encode;
import imlui.image.fill_mode;
import imlui.image.image_cache;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.mount;
import imlui.platform.memory;
import imlui.theme.dpi;
import imlui.runtime.background;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.ui.elements.image;
import imlui.test.file_lock;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;

namespace {

/// A copy of the bytes of tests/data/`file`.
std::vector<std::byte> testFile(std::string_view file) {
    static DirectoryMount data{IMLUI_TEST_DATA_DIR};
    const auto bytes = data.read(file);
    EXPECT_TRUE(bytes) << file;
    return bytes ? std::vector<std::byte>{bytes->bytes().begin(), bytes->bytes().end()} : std::vector<std::byte>{};
}

std::string_view asText(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

/// RGBA of pixel (x, y).
std::vector<int> pixel(const DecodedImage& image, int x, int y) {
    const auto i = static_cast<std::size_t>((y * image.width + x) * 4);
    return {image.rgba[i], image.rgba[i + 1], image.rgba[i + 2], image.rgba[i + 3]};
}

void expectNear(ImVec2 actual, ImVec2 expected, std::string_view what = {}) {
    EXPECT_NEAR(actual.x, expected.x, 0.01f) << what;
    EXPECT_NEAR(actual.y, expected.y, 0.01f) << what;
}

bool hasError(std::string_view part) {
    for (const auto& e : luaui::errors())
        if (e.find(part) != std::string::npos) return true;
    return false;
}

std::size_t countErrors(std::string_view part) {
    std::size_t n = 0;
    for (const auto& e : luaui::errors())
        if (e.find(part) != std::string::npos) ++n;
    return n;
}

/// The start of a PNG declaring a `width` x `height` RGBA image: the signature, the IHDR chunk and an empty IDAT
/// chunk (stb_image's header scan reads up to the first IDAT). Enough for the size check, which reads the header
/// only; the decoder fails on it (no pixel data).
std::string pngHeader(std::uint32_t width, std::uint32_t height, int bitDepth = 8, bool interlaced = false) {
    std::string png = "\x89PNG\r\n\x1a\n";
    const auto be32 = [&png](std::uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8)
            png += static_cast<char>((v >> shift) & 0xFF);
    };
    be32(13);
    png += "IHDR";
    be32(width);
    be32(height);
    png += static_cast<char>(bitDepth);
    png += std::string{"\x06\x00\x00", 3}; // RGBA, deflate, adaptive filters
    png += static_cast<char>(interlaced ? 1 : 0);
    be32(0); // the CRC: stb_image doesn't check it
    be32(0);
    png += "IDAT";
    be32(0);
    return png;
}

/// A whole `width` x 1 RGBA PNG, of transparent pixels.
std::string pngRow(std::uint16_t width) {
    const std::string row(1 + std::size_t{width} * 4, '\0'); // the filter's type, then the pixels
    const auto bytes = [](std::size_t v, std::initializer_list<int> shifts) {
        std::string out;
        for (const int shift : shifts) out += static_cast<char>((v >> shift) & 0xFF);
        return out;
    };
    // zlib's header and one stored block; its checksum and the chunks' aren't checked.
    const std::string data = "\x78\x01\x01" + bytes(row.size(), {0, 8}) + bytes(~row.size(), {0, 8}) + row + "sum.";
    return pngHeader(width, 1) + bytes(data.size(), {24, 16, 8, 0}) + "IDAT" + data + "crc." +
           bytes(0, {24, 16, 8, 0}) + "IEND" + "crc.";
}

/// A mount over tests/data that counts its reads.
class CountingMount final : public Mount {
public:
    [[nodiscard]] std::optional<ResourceData> read(std::string_view path) const override {
        ++m_reads;
        return m_data.read(path);
    }
    [[nodiscard]] bool exists(std::string_view path) const override { return m_data.exists(path); }
    [[nodiscard]] std::vector<std::string> list(std::string_view path) const override { return m_data.list(path); }
    [[nodiscard]] std::optional<ResourceTime> modified(std::string_view path) const override {
        return m_data.modified(path);
    }
    [[nodiscard]] std::string origin() const override { return "counting"; }
    [[nodiscard]] int reads() const { return m_reads; }

private:
    DirectoryMount m_data{IMLUI_TEST_DATA_DIR};
    mutable std::atomic<int> m_reads = 0;
};

} // namespace

// ------------------------------------------------------------------ decoding

TEST(ImageDecode, DecodesPngPixelsExactly) {
    const DecodedImage image = decodeImage(testFile("rgba_4x2.png"));
    ASSERT_TRUE(image.ok()) << image.error;
    EXPECT_EQ(image.width, 4);
    EXPECT_EQ(image.height, 2);
    ASSERT_EQ(image.rgba.size(), 4u * 2u * 4u);
    EXPECT_EQ(pixel(image, 0, 0), (std::vector{255, 0, 0, 255}));
    EXPECT_EQ(pixel(image, 2, 0), (std::vector{0, 0, 255, 255}));
    EXPECT_EQ(pixel(image, 1, 1), (std::vector{255, 0, 0, 128})) << "straight (not premultiplied) alpha";
    EXPECT_EQ(pixel(image, 2, 1)[3], 0);

    // The pixels are the decoder's buffer, not a copy of it, and moving the image keeps them in place.
    EXPECT_EQ(image.rgba.data(), image.pixels.get());
    DecodedImage moved = decodeImage(testFile("rgba_4x2.png"));
    const std::uint8_t* first = moved.rgba.data();
    const DecodedImage taken = std::move(moved);
    EXPECT_EQ(taken.rgba.data(), first);
    EXPECT_EQ(pixel(taken, 0, 0), (std::vector{255, 0, 0, 255}));
}

TEST(ImageDecode, DecodesJpegToOpaqueRgba) {
    const DecodedImage image = decodeImage(testFile("orange_8x8.jpg"));
    ASSERT_TRUE(image.ok()) << image.error;
    EXPECT_EQ(image.width, 8);
    EXPECT_EQ(image.height, 8);
    const auto p = pixel(image, 3, 5);
    EXPECT_NEAR(p[0], 200, 8);
    EXPECT_NEAR(p[1], 100, 8);
    EXPECT_NEAR(p[2], 50, 8);
    EXPECT_EQ(p[3], 255);
}

TEST(ImageDecode, ReportsUndecodableData) {
    const std::string text = "not an image";
    const DecodedImage garbage = decodeImage(std::as_bytes(std::span{text.data(), text.size()}));
    EXPECT_FALSE(garbage.ok());
    EXPECT_NE(garbage.error.find("not a PNG or JPEG"), std::string::npos) << garbage.error;
    EXPECT_TRUE(garbage.rgba.empty());

    EXPECT_EQ(decodeImage({}).error, "empty file");

    // A truncated PNG: the header is fine, the data isn't.
    const auto png = testFile("rgba_4x2.png");
    EXPECT_FALSE(decodeImage(std::span{png}.first(40)).ok());
    // Cut inside its header: it fails there, before the size check and the decoder, with the decoder's reason.
    const DecodedImage cut = decodeImage(std::span{png}.first(20));
    EXPECT_TRUE(cut.error.starts_with("not a PNG or JPEG image (") && cut.error.ends_with(")")) << cut.error;
    EXPECT_EQ(cut.width, 0);
    EXPECT_TRUE(cut.rgba.empty());
}

// A flat 16384 x 16384 PNG is about 1 MiB and would decode to 1 GiB (and its texture take as much again, where an
// allocation failure aborts): an image over maxImageBytes is rejected from its header, before decoding.
TEST(ImageDecode, RejectsImagesTooLargeFromTheHeader) {
    static_assert(maxImageBytes == std::size_t{8192} * 8192 * 4);
    for (const auto [w, h] : {std::pair{16384u, 16384u}, std::pair{8192u, 8193u}, std::pair{16384u, 4097u}}) {
        const std::string png = pngHeader(w, h);
        const DecodedImage image = decodeImage(std::as_bytes(std::span{png.data(), png.size()}));
        EXPECT_FALSE(image.ok()) << w << " x " << h;
        EXPECT_EQ(image.error, std::format("too large ({} x {} pixels; at most 256 MiB of pixels are decoded)", w, h));
        EXPECT_TRUE(image.rgba.empty());
        EXPECT_EQ(image.width, 0);
    }
    // At the limit the decoder runs (and fails here: the file has no pixel data).
    const std::string atLimit = pngHeader(8192, 8192);
    const DecodedImage image = decodeImage(std::as_bytes(std::span{atLimit.data(), atLimit.size()}));
    EXPECT_FALSE(image.ok());
    EXPECT_TRUE(image.error.starts_with("not a PNG or JPEG image")) << image.error;
}

namespace {

/// The start of a JPEG declaring a `width` x `height` image with 3 components, after an APP0 segment: SOI, APP0, and a
/// frame header (SOF0 baseline, or SOF2 progressive). Enough for the size check; the decoder fails on it.
std::string jpegHeader(std::uint16_t width, std::uint16_t height, bool progressive) {
    std::string jpeg{"\xFF\xD8\xFF\xE0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00", 20};
    jpeg += progressive ? "\xFF\xC2" : "\xFF\xC0";
    jpeg += std::string{"\x00\x11\x08", 3}; // length 17, 8 bits
    for (const std::uint16_t v : {height, width}) {
        jpeg += static_cast<char>(v >> 8);
        jpeg += static_cast<char>(v & 0xFF);
    }
    jpeg += std::string{"\x03\x01\x11\x00\x02\x11\x00\x03\x11\x00", 10}; // 3 components, 1x1, table 0
    return jpeg;
}

} // namespace

// stb_image keeps every coefficient of a progressive JPEG until its last scan, about twice a baseline JPEG's peak
// memory, so a progressive JPEG gets half the pixels (maxHeavyImageBytes), told apart by its frame header.
TEST(ImageDecode, AllowsProgressiveJpegsHalfThePixels) {
    static_assert(maxHeavyImageBytes == maxImageBytes / 2);
    const std::string progressive = jpegHeader(6000, 6000, true); // 137 MiB of pixels
    DecodedImage image = decodeImage(std::as_bytes(std::span{progressive.data(), progressive.size()}));
    EXPECT_EQ(image.error, "too large (6000 x 6000 pixels; at most 128 MiB of pixels are decoded from a progressive "
                           "JPEG)");
    const std::string baseline = jpegHeader(6000, 6000, false);
    image = decodeImage(std::as_bytes(std::span{baseline.data(), baseline.size()}));
    EXPECT_TRUE(image.error.starts_with("not a PNG or JPEG image")) << "decoded (and failed: no data): " << image.error;
    const std::string small = jpegHeader(4000, 4000, true);
    image = decodeImage(std::as_bytes(std::span{small.data(), small.size()}));
    EXPECT_TRUE(image.error.starts_with("not a PNG or JPEG image")) << image.error;
}

// A 16-bit PNG (its data and decoded image are twice an 8-bit one's) and an interlaced PNG (a buffer per pass) take
// about twice the memory too: half the pixels, told apart by the IHDR.
TEST(ImageDecode, AllowsWidePngsAndInterlacedPngsHalfThePixels) {
    const auto decode = [](const std::string& png) {
        return decodeImage(std::as_bytes(std::span{png.data(), png.size()}));
    };
    DecodedImage image = decode(pngHeader(6000, 6000, 16)); // 137 MiB of pixels
    EXPECT_EQ(image.error, "too large (6000 x 6000 pixels; at most 128 MiB of pixels are decoded from a 16-bit PNG)");
    image = decode(pngHeader(6000, 6000, 8, true));
    EXPECT_EQ(image.error,
              "too large (6000 x 6000 pixels; at most 128 MiB of pixels are decoded from an interlaced PNG)");
    image = decode(pngHeader(6000, 6000));
    EXPECT_TRUE(image.error.starts_with("not a PNG or JPEG image")) << "decoded (and failed: no data): " << image.error;
    for (const auto& small : {pngHeader(4000, 4000, 16), pngHeader(4000, 4000, 8, true)}) {
        image = decode(small);
        EXPECT_TRUE(image.error.starts_with("not a PNG or JPEG image")) << image.error;
    }
}

namespace {

/// A whole `width` x `height` RGBA PNG whose image data inflates to `rawBytes` zeros, about a thousandth of that in the
/// file: a zlib stream of one literal and matches of 258 bytes at distance 1, all in one fixed-Huffman block.
std::string zerosPng(std::uint32_t width, std::uint32_t height, std::size_t rawBytes, int bitDepth = 8,
                     bool interlaced = false) {
    std::string data = "\x78\x01";
    std::uint32_t buffer = 0;
    int held = 0;
    const auto bits = [&](std::uint32_t value, int count) { // least significant first
        buffer |= value << held;
        for (held += count; held >= 8; held -= 8, buffer >>= 8)
            data += static_cast<char>(buffer & 0xFF);
    };
    bits(0b011, 3);      // the last block, fixed codes
    bits(0b00001100, 8); // literal 0 (its code 00110000, the first bit first)
    for (std::size_t done = 1; done < rawBytes; done += 258) {
        bits(0b10100011, 8); // length 258 (code 11000101)
        bits(0, 5);          // distance 1
    }
    bits(0, 7); // the end of the block
    bits(0, 7); // to a whole byte
    const auto be32 = [](std::size_t v) {
        std::string out;
        for (const int shift : {24, 16, 8, 0})
            out += static_cast<char>((v >> shift) & 0xFF);
        return out;
    };
    data += "sum."; // the checksums aren't checked
    return pngHeader(width, height, bitDepth, interlaced) + be32(data.size()) + "IDAT" + data + "crc." + be32(0) +
           "IEND" + "crc.";
}

} // namespace

// stb_image inflates all the image data of a PNG before it looks at it, so a 1 x 1 PNG of 1 MB could take more than a
// GB: what the decoder may allocate is limited by the size the header declares.
TEST(ImageDecode, LimitsTheMemoryToWhatTheDeclaredSizeTakes) {
    const auto decode = [](const std::string& png) {
        return decodeImage(std::as_bytes(std::span{png.data(), png.size()}));
    };
    const DecodedImage bomb = decode(zerosPng(1, 1, std::size_t{64} << 20));
    EXPECT_FALSE(bomb.ok());
    EXPECT_EQ(bomb.error, "its data takes far more memory than 1 x 1 pixels do");
    EXPECT_TRUE(bomb.rgba.empty());
    EXPECT_EQ(bomb.width, 0);

    // A limit of its own decode only: the next one has the memory its size takes, here 16-bit interlaced pixels, whose
    // data is a bit longer than stb_image's first guess, so that its buffer doubles.
    constexpr std::uint32_t side = 2048;
    const DecodedImage heavy =
        decode(zerosPng(side, side, std::size_t{side} * side * 8 + std::size_t{side} * 2, 16, true));
    ASSERT_TRUE(heavy.ok()) << heavy.error;
    EXPECT_EQ(heavy.rgba.size(), std::size_t{side} * side * 4);
    // Data with something after the pixels (some encoders pad it) is still read.
    EXPECT_TRUE(decode(zerosPng(1, 1, 100'000)).ok());
    EXPECT_TRUE(decode(zerosPng(side, side, std::size_t{side} * side * 5)).ok());
}

// ------------------------------------------------------------------ sizes and fill modes

TEST(ImageFill, SizesFromNaturalSizeScaleAndAspect) {
    const ImVec2 natural{200, 100};
    expectNear(imageSize(natural, 1.0f, 0, 0), {200, 100});
    expectNear(imageSize(natural, 1.5f, 0, 0), {300, 150}, "natural size x the DPI scale");
    expectNear(imageSize(natural, 1.5f, 100, 0), {100, 50}, "width only: the height keeps the aspect ratio");
    expectNear(imageSize(natural, 1.5f, 0, 30), {60, 30}, "height only");
    expectNear(imageSize(natural, 1.5f, 10, 20), {10, 20}, "both set: as given");
    expectNear(imageSize({0, 0}, 2.0f, 0, 0), {0, 0}, "no image yet");
    expectNear(imageSize({0, 0}, 2.0f, 40, 0), {40, 0});
}

TEST(ImageFill, PlacesQuadsPerFillMode) {
    const ImVec2 natural{200, 100}; // 2:1
    const ImVec2 pos{10, 20};
    const ImVec2 box{100, 100};

    auto quads = placeImage(pos, box, natural, 1.0f, FillMode::Stretch);
    ASSERT_EQ(quads.size(), 1u);
    expectNear(quads[0].min, {10, 20});
    expectNear(quads[0].max, {110, 120});
    expectNear(quads[0].uvMin, {0, 0});
    expectNear(quads[0].uvMax, {1, 1});

    quads = placeImage(pos, box, natural, 1.0f, FillMode::Fit); // 100 x 50, centered vertically
    ASSERT_EQ(quads.size(), 1u);
    expectNear(quads[0].min, {10, 45});
    expectNear(quads[0].max, {110, 95});
    expectNear(quads[0].uvMax, {1, 1});

    quads = placeImage(pos, box, natural, 1.0f, FillMode::Crop); // 200 x 100 scaled to cover: the middle half
    ASSERT_EQ(quads.size(), 1u);
    expectNear(quads[0].min, {10, 20});
    expectNear(quads[0].max, {110, 120});
    expectNear(quads[0].uvMin, {0.25f, 0});
    expectNear(quads[0].uvMax, {0.75f, 1});

    // Tiles of 40 x 20 px (natural 20 x 10 at scale 2) in 100 x 30: 3 columns (the last half) x 2 rows (the last
    // half).
    quads = placeImage(pos, {100, 30}, {20, 10}, 2.0f, FillMode::Tile);
    ASSERT_EQ(quads.size(), 6u);
    expectNear(quads[0].min, {10, 20});
    expectNear(quads[0].max, {50, 40});
    expectNear(quads[2].min, {90, 20});
    expectNear(quads[2].max, {110, 40});
    expectNear(quads[2].uvMax, {0.5f, 1});
    expectNear(quads[5].max, {110, 50});
    expectNear(quads[5].uvMax, {0.5f, 0.5f});

    EXPECT_TRUE(placeImage(pos, {0, 10}, natural, 1.0f, FillMode::Fit).empty()) << "nothing to draw into";
}

// ------------------------------------------------------------------ the cache

TEST(ImageCache, DecodesOncePerNameAndRegistersATexture) {
    test::HeadlessFrame h; // an ImGui context for the textures
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();

    const auto& first = cache.get("app:/rgba_4x2.png");
    ASSERT_TRUE(first.ready()) << first.error();
    EXPECT_EQ(first.width(), 4);
    EXPECT_EQ(first.height(), 2);
    EXPECT_EQ(cache.decodeCount(), 1u);
    const ImTextureRef texture = first.texture();
    ASSERT_NE(texture._TexData, nullptr);
    EXPECT_EQ(texture._TexData->Status, ImTextureStatus_WantCreate) << "the backend uploads it";
    EXPECT_EQ(texture._TexData->Width, 4);

    const auto& again = cache.get("app:/rgba_4x2.png");
    EXPECT_EQ(&again, &first) << "a hit";
    EXPECT_EQ(cache.decodeCount(), 1u);

    EXPECT_TRUE(cache.get("app:/orange_8x8.jpg").ready());
    EXPECT_EQ(cache.decodeCount(), 2u) << "another name is a miss";
    EXPECT_EQ(cache.names(), (std::vector<std::string>{"app:/orange_8x8.jpg", "app:/rgba_4x2.png"}));

    cache.clear();
    EXPECT_FALSE(cache.contains("app:/rgba_4x2.png"));
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").ready());
    EXPECT_EQ(cache.decodeCount(), 3u);
}

TEST(ImageCache, CachesFailuresWithAClearMessage) {
    test::TempDir dir;
    dir.write("broken.png", "this is not a png");
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();

    const auto& missing = cache.get("app:/missing.png");
    EXPECT_FALSE(missing.ready());
    EXPECT_EQ(missing.error(), "image 'app:/missing.png' not found");
    EXPECT_EQ(missing.texture()._TexData, nullptr);
    EXPECT_EQ(missing.width(), 0);

    const auto& broken = cache.get("app:/broken.png");
    EXPECT_FALSE(broken.ready());
    EXPECT_NE(broken.error().find("image 'app:/broken.png': not a PNG or JPEG image"), std::string::npos)
        << broken.error();

    dir.write("huge.png", pngHeader(16384, 16384));
    const auto& huge = cache.get("app:/huge.png");
    EXPECT_FALSE(huge.ready());
    EXPECT_EQ(huge.error(), "image 'app:/huge.png': too large (16384 x 16384 pixels; at most 256 MiB of pixels are "
                            "decoded)");
    EXPECT_EQ(cache.bytes(), 0u);

    cache.get("app:/missing.png");
    cache.get("app:/broken.png");
    cache.get("app:/huge.png");
    EXPECT_EQ(cache.decodeCount(), 3u) << "a failure is cached too";
    EXPECT_EQ(cache.refresh(), 0u) << "nothing changed";
}

TEST(ImageCache, RefreshDropsImagesWhoseFileChanged) {
    test::TempDir dir;
    dir.write("pic.png", asText(testFile("rgba_4x2.png")));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();

    EXPECT_EQ(cache.get("app:/pic.png").width(), 4);
    EXPECT_FALSE(cache.get("app:/later.png").ready());
    EXPECT_EQ(cache.refresh(), 0u);

    dir.write("pic.png", asText(testFile("orange_8x8.jpg"))); // the content decides the format, not the name
    dir.touch("pic.png", 10);
    dir.write("later.png", asText(testFile("rgba_4x2.png")));
    EXPECT_EQ(cache.refresh(), 2u) << "a changed file, and a missing one that appeared";
    EXPECT_FALSE(cache.contains("app:/pic.png"));

    const auto& reloaded = cache.get("app:/pic.png");
    ASSERT_TRUE(reloaded.ready()) << reloaded.error();
    EXPECT_EQ(reloaded.width(), 8);
    EXPECT_TRUE(cache.get("app:/later.png").ready());
    EXPECT_EQ(cache.decodeCount(), 4u);
}

// An image whose file can't be opened when it is first asked for (an editor holding it) fails, and is decoded again
// once it opens: its time then differs from the one cached with the failure (none, while it couldn't be read), where
// refresh() used to see nothing change and kept the failure for good.
TEST(ImageCache, RefreshRetriesAFileThatCouldntBeRead) {
    test::TempDir dir;
    dir.write("pic.png", asText(testFile("rgba_4x2.png")));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    {
        test::FileLock lock{dir.path() / "pic.png"};
        if (!lock.locked()) GTEST_SKIP() << "can't lock a file here";
        EXPECT_FALSE(cache.get("app:/pic.png").ready());
        cache.refresh(); // may drop it once more (its time when asked for, then none): it fails again
        EXPECT_FALSE(cache.get("app:/pic.png").ready());
        EXPECT_EQ(cache.refresh(), 0u) << "still locked: nothing to decode again";
        EXPECT_FALSE(cache.get("app:/pic.png").ready());
    }
    EXPECT_EQ(cache.refresh(), 1u) << "opens again";
    const auto& image = cache.get("app:/pic.png");
    ASSERT_TRUE(image.ready()) << image.error();
    EXPECT_EQ(image.width(), 4);
    EXPECT_EQ(cache.refresh(), 0u);
}

// refresh(times): the times were read beforehand (the engine's background scan); only the images named are checked.
TEST(ImageCache, RefreshWithTimesReadBeforehand) {
    test::TempDir dir;
    dir.write("a.png", asText(testFile("rgba_4x2.png")));
    dir.write("b.png", asText(testFile("rgba_4x2.png")));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    EXPECT_TRUE(cache.get("app:/a.png").ready());
    EXPECT_TRUE(cache.get("app:/b.png").ready());
    EXPECT_FALSE(cache.get("app:/c.png").ready());
    const auto timeOf = [&](const char* name) { return h.resources().modified(name); };
    std::map<std::string, std::optional<ResourceTime>> times{{"app:/a.png", timeOf("app:/a.png")},
                                                             {"app:/c.png", std::nullopt}};
    EXPECT_EQ(cache.refresh(times), 0u) << "unchanged; b.png wasn't asked about";
    dir.touch("b.png", 10);
    EXPECT_EQ(cache.refresh(times), 0u) << "b.png still isn't asked about";
    times["app:/b.png"] = timeOf("app:/b.png");
    dir.write("c.png", asText(testFile("rgba_4x2.png")));
    times["app:/c.png"] = timeOf("app:/c.png");
    EXPECT_EQ(cache.refresh(times), 2u) << "b.png changed, c.png appeared";
    EXPECT_TRUE(cache.contains("app:/a.png"));
    EXPECT_FALSE(cache.contains("app:/b.png"));
    EXPECT_FALSE(cache.contains("app:/c.png"));
}

TEST(ImageCache, KeepsUploadedTexturesUntilTheBackendDestroyedThem) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    ImTextureData* texture = cache.get("app:/rgba_4x2.png").texture()._TexData;
    ASSERT_NE(texture, nullptr);
    // Pretend a backend uploaded it.
    texture->SetTexID(ImTextureID{42});
    texture->SetStatus(ImTextureStatus_OK);

    cache.clear();
    EXPECT_TRUE(texture->WantDestroyNextFrame) << "handed to the backend";
    cache.collect();
    EXPECT_EQ(texture->Status, ImTextureStatus_OK) << "still alive: not destroyed yet";

    // The backend destroys it.
    texture->SetTexID(imgui::invalidTextureId);
    texture->SetStatus(ImTextureStatus_Destroyed);
    cache.collect(); // deletes it (ASan would flag a leak or a use after free)
}

// A deleted texture leaves the backend's list too (PlatformIO.Textures, which ImGui rebuilds only at the end of a frame):
// an app that quits before another frame shuts its backend down over that list, which would read the freed texture.
TEST(ImageCache, DeletedTexturesLeaveTheBackendsTextureList) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    const auto listed = [](ImTextureData* texture) { return ImGui::GetPlatformIO().Textures.contains(texture); };

    // Never uploaded: release() deletes it at once.
    ImTextureData* texture = cache.get("app:/rgba_4x2.png").texture()._TexData;
    ASSERT_NE(texture, nullptr);
    h.renderFrame("none"); // the frame's end lists it
    ASSERT_TRUE(listed(texture));
    cache.clear();
    EXPECT_FALSE(listed(texture));

    // Uploaded: collect() deletes it once the backend destroyed it.
    texture = cache.get("app:/rgba_4x2.png").texture()._TexData;
    ASSERT_NE(texture, nullptr);
    h.renderFrame("none");
    ASSERT_TRUE(listed(texture));
    texture->SetTexID(ImTextureID{42}); // pretend a backend uploaded it
    texture->SetStatus(ImTextureStatus_OK);
    cache.clear();
    cache.collect();
    EXPECT_TRUE(listed(texture)) << "not destroyed yet";
    texture->SetTexID(imgui::invalidTextureId);
    texture->SetStatus(ImTextureStatus_Destroyed);
    cache.collect(); // deletes it
    EXPECT_FALSE(listed(texture));
    clearFrameRequests();
}

// An image longer than the device's textures can be fails with an error (the renderer would end the app over it).
TEST(ImageCache, FailsImagesLongerThanTheDevicesTextures) {
    test::TempDir dir;
    dir.write("long.png", pngRow(ImageCache::guaranteedTextureSize));
    dir.write("longer.png", pngRow(ImageCache::guaranteedTextureSize + 1));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    int asked = 0;
    cache.setMaxTextureSize([&asked] { return ++asked, ImageCache::guaranteedTextureSize; });

    const auto& fits = cache.get("app:/long.png");
    EXPECT_TRUE(fits.ready()) << fits.error();
    EXPECT_EQ(asked, 0) << "every device has textures that long";
    const auto& longer = cache.get("app:/longer.png");
    EXPECT_FALSE(longer.ready());
    EXPECT_EQ(longer.error(), "image 'app:/longer.png': too large for the graphics device (2049 x 1 pixels; at most "
                              "2048 a side)");
    EXPECT_EQ(longer.texture()._TexData, nullptr);

    cache.clear();
    cache.setMaxTextureSize([] { return 4096; });
    EXPECT_TRUE(cache.get("app:/longer.png").ready()) << "another device";
}

// What a renderer that starts again after its device was lost leaves: textures destroyed, without pixels to upload.
TEST(ImageCache, ClearDeletesTexturesThatWentWithTheDevice) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    ImTextureData* texture = cache.get("app:/rgba_4x2.png").texture()._TexData;
    ASSERT_NE(texture, nullptr);
    texture->SetTexID(ImTextureID{42}); // pretend a backend uploaded it
    texture->SetStatus(ImTextureStatus_OK);
    cache.collect(); // frees the pixels
    ASSERT_EQ(texture->Pixels, nullptr);
    texture->SetTexID(imgui::invalidTextureId);
    texture->SetStatus(ImTextureStatus_Destroyed);

    cache.clear();
    EXPECT_EQ(cache.textureCount(), 0u) << "none waits for a backend that no longer knows it";
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").ready());
    clearFrameRequests();
}

// Once the backend uploaded a texture (its status is OK), collect() frees the CPU copy of its pixels: an image costs
// its pixels once. A texture released meanwhile asks for the frame in which the backend destroys it.
TEST(ImageCache, FreesThePixelsOnceUploadedAndAsksForTheFrameThatDestroysReleasedTextures) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    ImTextureData* texture = cache.get("app:/rgba_4x2.png").texture()._TexData;
    ASSERT_NE(texture, nullptr);
    cache.collect();
    EXPECT_NE(texture->Pixels, nullptr) << "not uploaded yet: the backend still needs them";
    texture->SetTexID(ImTextureID{42}); // pretend a backend uploaded it
    texture->SetStatus(ImTextureStatus_OK);
    cache.collect();
    EXPECT_EQ(texture->Pixels, nullptr);
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").ready());
    EXPECT_EQ(cache.bytes(), 32u) << "still counted: the GPU holds them";

    clearFrameRequests();
    cache.clear();
    cache.collect();
    EXPECT_EQ(secondsUntilFrame(), 0.0) << "a frame for the backend to destroy the released texture";
    texture->SetTexID(imgui::invalidTextureId);
    texture->SetStatus(ImTextureStatus_Destroyed);
    clearFrameRequests();
    cache.collect(); // deletes it
    EXPECT_GT(secondsUntilFrame(), 0.0) << "nothing left to destroy";
    clearFrameRequests();
}

// A decode whose image was dropped before it started skips its work (it would be ignored): no read, no decode.
TEST(ImageCache, SkipsADecodeNoLongerWanted) {
    test::HeadlessFrame h;
    auto mount = std::make_shared<CountingMount>();
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setAsync(true);
    // Both decode workers busy, so the decode below waits in the queue. The latches are shared with the jobs: nothing
    // waits for a job to return from release.wait(), which can outlast the test's frame.
    auto started = std::make_shared<std::latch>(static_cast<std::ptrdiff_t>(decodeThreadLimit));
    auto release = std::make_shared<std::latch>(1);
    for (std::size_t i = 0; i < decodeThreadLimit; ++i)
        runInBackground(
            [started, release](std::stop_token) {
                started->count_down();
                release->wait();
            },
            BackgroundLane::Decodes);
    started->wait();
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").loading());
    cache.clear();
    release->count_down();
    ASSERT_TRUE(cache.waitForPending());
    EXPECT_EQ(mount->reads(), 0);
    EXPECT_FALSE(cache.contains("app:/rgba_4x2.png"));
    // Asked for again: decoded.
    const auto& again = cache.get("app:/rgba_4x2.png");
    ASSERT_TRUE(cache.waitForPending());
    EXPECT_TRUE(again.ready()) << again.error();
    EXPECT_EQ(mount->reads(), 1);
    clearPosted();
    clearFrameRequests();
}

// The byte budget: after a frame, the images drawn least recently go until the cache fits, never one drawn in the
// current or the previous frame; an evicted image is decoded again when it's next drawn. (The harness collects after
// each frame, like the Engine; an image fetched between frames counts as drawn in the frame before.)
TEST(ImageCache, EvictsTheLeastRecentlyDrawnImagesOverItsBudget) {
    test::TempDir dir;
    for (const char* name : {"a.png", "b.png", "c.png"})
        dir.write(name, asText(testFile("rgba_4x2.png"))); // 4 x 2 x 4 = 32 bytes each
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    EXPECT_EQ(cache.budget(), ImageCache::defaultBudget);
    EXPECT_EQ(ImageCache::defaultBudget, std::size_t{64} << 20);
    cache.setIdleSeconds(0); // the budget alone
    cache.setBudget(64);
    const auto frame = [&] { h.renderFrame("nothing"); };

    frame();
    EXPECT_TRUE(cache.get("app:/a.png").ready());
    frame();
    EXPECT_TRUE(cache.get("app:/b.png").ready());
    frame();
    EXPECT_TRUE(cache.get("app:/c.png").ready());
    EXPECT_EQ(cache.bytes(), 96u);
    frame(); // over budget: `a` (drawn longest ago) goes, `b` is enough to keep
    EXPECT_FALSE(cache.contains("app:/a.png"));
    EXPECT_TRUE(cache.contains("app:/b.png"));
    EXPECT_TRUE(cache.contains("app:/c.png"));
    EXPECT_EQ(cache.bytes(), 64u);
    EXPECT_EQ(cache.decodeCount(), 3u);

    // Drawn in this frame: kept over budget, until two frames later.
    cache.setBudget(1);
    cache.get("app:/b.png");
    cache.get("app:/c.png");
    frame();
    EXPECT_EQ(cache.names(), (std::vector<std::string>{"app:/b.png", "app:/c.png"})) << "drawn in the previous frame";
    frame();
    EXPECT_TRUE(cache.names().empty());
    EXPECT_EQ(cache.bytes(), 0u);

    // Evicted images decode again.
    EXPECT_TRUE(cache.get("app:/a.png").ready());
    EXPECT_EQ(cache.decodeCount(), 4u);
}

// A failure costs no bytes: it stays cached, so a missing file is reported once, whatever the budget.
TEST(ImageCache, KeepsFailuresAndAnUnlimitedBudget) {
    test::TempDir dir;
    for (const char* name : {"a.png", "b.png"})
        dir.write(name, asText(testFile("rgba_4x2.png")));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    const auto frame = [&] { h.renderFrame("nothing"); };

    cache.setBudget(1);
    EXPECT_FALSE(cache.get("app:/missing.png").ready());
    EXPECT_EQ(cache.bytes(), 0u);
    for (int i = 0; i < 3; ++i)
        frame();
    EXPECT_TRUE(cache.contains("app:/missing.png"));
    cache.get("app:/missing.png");
    EXPECT_EQ(cache.decodeCount(), 1u);

    // 0: no limit.
    cache.setBudget(0);
    cache.get("app:/a.png");
    cache.get("app:/b.png");
    for (int i = 0; i < 3; ++i)
        frame();
    EXPECT_EQ(cache.bytes(), 64u);
    EXPECT_EQ(cache.names().size(), 3u);
}

// Failures are kept up to maxFailures: beyond that, those asked for least recently go (never one asked for in the
// current or the previous frame), so made-up names can't grow the cache without bound.
TEST(ImageCache, KeepsAtMostMaxFailures) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    const auto frame = [&] { h.renderFrame("nothing"); };
    const std::size_t extra = 10;
    for (std::size_t i = 0; i < ImageCache::maxFailures + extra; ++i)
        EXPECT_FALSE(cache.get(std::format("app:/missing/{:04}.png", i)).ready());
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").ready());
    frame();
    EXPECT_EQ(cache.names().size(), ImageCache::maxFailures + extra + 1) << "asked for in the previous frame";
    // Asked for again now: these stay; the others, asked for longest ago, go first.
    for (std::size_t i = ImageCache::maxFailures; i < ImageCache::maxFailures + extra; ++i)
        cache.get(std::format("app:/missing/{:04}.png", i));
    frame();
    frame();
    EXPECT_EQ(cache.names().size(), ImageCache::maxFailures + 1);
    EXPECT_FALSE(cache.contains("app:/missing/0000.png"));
    EXPECT_FALSE(cache.contains(std::format("app:/missing/{:04}.png", extra - 1)));
    EXPECT_TRUE(cache.contains(std::format("app:/missing/{:04}.png", extra)));
    EXPECT_TRUE(cache.contains(std::format("app:/missing/{:04}.png", ImageCache::maxFailures + extra - 1)));
    EXPECT_TRUE(cache.contains("app:/rgba_4x2.png")) << "images aren't failures";
}

// Equivalent names are one image: get() and contains() normalize them.
TEST(ImageCache, NormalizesNames) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    const auto& image = cache.get("app:/./rgba_4x2.png");
    ASSERT_TRUE(image.ready()) << image.error();
    EXPECT_EQ(image.name(), "app:/rgba_4x2.png");
    EXPECT_EQ(&cache.get("app://x/../rgba_4x2.png"), &image);
    EXPECT_EQ(&cache.get("app:/rgba_4x2.png"), &image);
    EXPECT_TRUE(cache.contains("app:/x/../rgba_4x2.png"));
    EXPECT_EQ(cache.decodeCount(), 1u);
    EXPECT_EQ(cache.names(), (std::vector<std::string>{"app:/rgba_4x2.png"}));
    EXPECT_EQ(cache.get("not a name").error(), "image 'not a name' not found");
}

// The texture takes the decoder's pixel buffer: the pixels are the decoded ones, set up as ImTextureData::Create()
// would (and freed the decoder's way when the texture goes: ASan would flag a mismatch or a leak).
TEST(ImageCache, TexturesTakeTheDecodedPixels) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    ImTextureData* texture = cache.get("app:/rgba_4x2.png").texture()._TexData;
    ASSERT_NE(texture, nullptr);
    EXPECT_EQ(texture->Format, ImTextureFormat_RGBA32);
    EXPECT_EQ(texture->BytesPerPixel, 4);
    EXPECT_EQ(texture->GetSizeInBytes(), 4 * 2 * 4);
    EXPECT_TRUE(texture->UseColors);
    const DecodedImage decoded = decodeImage(testFile("rgba_4x2.png"));
    ASSERT_TRUE(decoded.ok());
    EXPECT_TRUE(std::ranges::equal(std::span{texture->Pixels, decoded.rgba.size()}, decoded.rgba));
    cache.clear();
}

// With setAsync(true), get() returns a loading image at once and the decode runs on the background pool; its result is
// taken by a later get() or collect() (or waitForPending()), and a frame is asked for through the main-thread queue.
TEST(ImageCache, DecodesInTheBackground) {
    test::TempDir dir;
    dir.write("pic.png", asText(testFile("rgba_4x2.png")));
    dir.write("other.png", asText(testFile("orange_8x8.jpg")));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    EXPECT_FALSE(cache.async());
    cache.setAsync(true);
    clearPosted();
    clearFrameRequests();

    const auto& pic = cache.get("app:/pic.png");
    EXPECT_TRUE(pic.loading());
    EXPECT_FALSE(pic.ready());
    EXPECT_EQ(pic.error(), "");
    EXPECT_EQ(pic.texture()._TexData, nullptr);
    EXPECT_EQ(cache.bytes(), 0u);
    const auto& missing = cache.get("app:/missing.png");
    EXPECT_TRUE(missing.loading());
    EXPECT_EQ(cache.decodeCount(), 2u);

    ASSERT_TRUE(cache.waitForPending());
    EXPECT_EQ(cache.pendingCount(), 0u);
    EXPECT_EQ(&cache.get("app:/pic.png"), &pic) << "the same entry, now ready";
    EXPECT_FALSE(pic.loading());
    ASSERT_TRUE(pic.ready()) << pic.error();
    EXPECT_EQ(pic.width(), 4);
    EXPECT_EQ(pic.texture()._TexData->Status, ImTextureStatus_WantCreate);
    EXPECT_EQ(cache.bytes(), 32u);
    EXPECT_EQ(missing.error(), "image 'app:/missing.png' not found");
    EXPECT_EQ(cache.decodeCount(), 2u);
    // The finished decodes asked for a frame, on the main thread: one post for both (the first result found the inbox
    // empty, the second didn't).
    EXPECT_EQ(postedCount(), 1u);
    runPosted();
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    clearFrameRequests();

    // A file that changes while it decodes: refresh() leaves the loading image alone (its time isn't known yet: the
    // decode reads it, off the main thread, before the bytes). Whichever version the decode read, the image ends up
    // as the new one: the old one carries the old time, which the next refresh() sees differ.
    const auto& other = cache.get("app:/other.png");
    EXPECT_TRUE(other.loading());
    dir.write("other.png", asText(testFile("rgba_4x2.png")));
    dir.touch("other.png", 10);
    EXPECT_EQ(cache.refresh(), 0u) << "still loading";
    EXPECT_TRUE(cache.contains("app:/other.png"));
    ASSERT_TRUE(cache.waitForPending());
    cache.refresh(); // drops it when the decode read the old version
    const auto& again = cache.get("app:/other.png");
    ASSERT_TRUE(cache.waitForPending());
    ASSERT_TRUE(again.ready()) << again.error();
    EXPECT_EQ(again.width(), 4);
    EXPECT_EQ(cache.refresh(), 0u) << "decoded with the new version's time";

    // The time comes with the result: a file changed after its decode finished is dropped by refresh().
    dir.touch("other.png", 20);
    EXPECT_EQ(cache.refresh(), 1u);
    EXPECT_FALSE(cache.contains("app:/other.png"));

    // collect() (after each frame) takes finished results too.
    cache.clear();
    const auto& late = cache.get("app:/pic.png");
    // Not waitForPending(): it would take the result itself. Without the decode finished the rest tests nothing.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
    while (backgroundTaskCount() > 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    ASSERT_EQ(backgroundTaskCount(), 0u) << "the decode didn't finish in 30 s";
    EXPECT_TRUE(late.loading());
    h.renderFrame("nothing");
    EXPECT_TRUE(late.ready()) << late.error();
    clearPosted();
    clearFrameRequests();
}

// A cache destroyed while its decodes run: they finish into the shared inbox and are freed with it (ASan would flag a
// use after free or a leak).
TEST(ImageCache, OutlivedByItsBackgroundDecodes) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    {
        ImageCache cache{h.resources()};
        cache.setAsync(true);
        for (const char* name : {"app:/rgba_4x2.png", "app:/orange_8x8.jpg", "app:/missing.png"})
            EXPECT_TRUE(cache.get(name).loading());
    }
    for (int i = 0; i < 200 && backgroundTaskCount() > 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    clearPosted();
}

namespace {

/// A mount over tests/data whose reads run out of memory, `failures` of them, then work.
class ShortOfMemoryMount final : public Mount {
public:
    explicit ShortOfMemoryMount(int failures) : m_failures{failures} {}
    [[nodiscard]] std::optional<ResourceData> read(std::string_view path) const override {
        ++m_reads;
        if (m_reads <= m_failures) throw std::bad_alloc{};
        return m_data.read(path);
    }
    [[nodiscard]] bool exists(std::string_view path) const override { return m_data.exists(path); }
    [[nodiscard]] std::vector<std::string> list(std::string_view path) const override { return m_data.list(path); }
    [[nodiscard]] std::optional<ResourceTime> modified(std::string_view path) const override {
        return m_data.modified(path);
    }
    [[nodiscard]] std::string origin() const override { return "short of memory"; }
    [[nodiscard]] int reads() const { return m_reads; }

private:
    DirectoryMount m_data{IMLUI_TEST_DATA_DIR};
    int m_failures;
    mutable std::atomic<int> m_reads = 0;
};

} // namespace

// Reading or decoding an image may throw (no memory for it at that moment): the image fails with the reason, and is
// tried again a few times, seconds apart, so that it doesn't stay broken until the app restarts.
TEST(ImageCache, TriesAnImageThatThrewAgain) {
    const std::string source = "app:/rgba_4x2.png";
    for (const bool async : {false, true}) {
        SCOPED_TRACE(async ? "in the background" : "in get()");
        // Memory again for the second try; and never.
        for (const int failures : {1, 1000}) {
            test::HeadlessFrame h;
            const auto mount = std::make_shared<ShortOfMemoryMount>(failures);
            h.resources().mount("app:/", mount);
            ImageCache& cache = h.images();
            cache.setAsync(async);
            // A frame that draws the image, `seconds` after the last one.
            const auto frame = [&](double seconds) -> const ImageCache::Image& {
                h.advanceTime(seconds);
                h.renderFrame("nothing");
                static_cast<void>(cache.get(source));
                EXPECT_TRUE(cache.waitForPending());
                return cache.get(source);
            };
            clearFrameRequests();
            const ImageCache::Image& first = frame(0);
            EXPECT_FALSE(first.ready());
            EXPECT_FALSE(first.loading());
            EXPECT_TRUE(first.error().starts_with("image 'app:/rgba_4x2.png': can't be read now (")) << first.error();
            EXPECT_EQ(cache.failureCount(), 1u);
            EXPECT_EQ(mount->reads(), 1);
            clearPosted();
            EXPECT_LE(secondsUntilFrame(), 60.0) << "an idle app renders the frame that tries again";

            // Not on the next frames.
            for (int i = 0; i < 5; ++i)
                EXPECT_FALSE(frame(0.01).ready());
            EXPECT_EQ(mount->reads(), 1);

            for (int i = 0; i < 20; ++i)
                static_cast<void>(frame(60));
            if (failures == 1) {
                EXPECT_TRUE(frame(0.01).ready()) << frame(0).error();
                EXPECT_EQ(mount->reads(), 2);
                EXPECT_EQ(cache.failureCount(), 0u);
            } else {
                EXPECT_FALSE(frame(0.01).ready());
                EXPECT_EQ(mount->reads(), 4) << "a few times, not for ever";
                EXPECT_EQ(cache.failureCount(), 1u);
            }
            luaui::clearErrors();
            clearPosted();
            clearFrameRequests();
        }
    }
}

// ------------------------------------------------------------------ idle eviction, and memory given back

namespace {

/// An uncompressed `width` x `height` RGBA PNG (stored deflate blocks; stb_image checks neither CRCs nor the Adler
/// sum), every byte `fill`: a large image without a large file in the repository.
std::string rawPng(std::uint32_t width, std::uint32_t height, std::uint8_t fill = 0x80) {
    std::string png = "\x89PNG\r\n\x1a\n";
    const auto be32 = [](std::string& out, std::uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8)
            out += static_cast<char>((v >> shift) & 0xFF);
    };
    const auto chunk = [&](std::string_view type, const std::string& data) {
        be32(png, static_cast<std::uint32_t>(data.size()));
        png += type;
        png += data;
        be32(png, 0); // the CRC, unchecked
    };
    std::string ihdr;
    be32(ihdr, width);
    be32(ihdr, height);
    ihdr += std::string{"\x08\x06\x00\x00\x00", 5}; // 8 bits, RGBA, deflate, adaptive filters, not interlaced
    chunk("IHDR", ihdr);
    std::string raw;
    raw.reserve(static_cast<std::size_t>(height) * (width * 4 + 1));
    for (std::uint32_t y = 0; y < height; ++y) {
        raw += '\0'; // filter: none
        raw.append(static_cast<std::size_t>(width) * 4, static_cast<char>(fill));
    }
    std::string z = "\x78\x01";
    for (std::size_t at = 0; at < raw.size(); at += 65535) {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - at);
        z += static_cast<char>(at + n == raw.size() ? 1 : 0);
        z += static_cast<char>(n & 0xFF);
        z += static_cast<char>(n >> 8);
        z += static_cast<char>(~n & 0xFF);
        z += static_cast<char>((~n >> 8) & 0xFF);
        z.append(raw, at, n);
    }
    be32(z, 0); // the Adler sum, unchecked
    chunk("IDAT", z);
    chunk("IEND", "");
    return png;
}

/// A mount that answers every `*.png` name with the same bytes.
class SamePngMount final : public Mount {
public:
    explicit SamePngMount(std::string png) : m_png{std::move(png)} {}
    [[nodiscard]] std::optional<ResourceData> read(std::string_view path) const override {
        if (!path.ends_with(".png")) return std::nullopt;
        return ResourceData{std::as_bytes(std::span{m_png.data(), m_png.size()})};
    }
    [[nodiscard]] bool exists(std::string_view path) const override { return path.ends_with(".png"); }
    [[nodiscard]] std::vector<std::string> list(std::string_view) const override { return {}; }
    [[nodiscard]] std::optional<ResourceTime> modified(std::string_view) const override { return std::nullopt; }
    [[nodiscard]] std::string origin() const override { return "same png"; }
    [[nodiscard]] bool mayChange() const override { return false; }

private:
    std::string m_png;
};

/// What a renderer backend does with the texture list in a frame (ImGui_ImplOpenGL3_UpdateTexture,
/// ImGui_ImplSDLGPU3_UpdateTexture): creates those that want it, destroys those released a frame ago.
void backendFrame() {
    static std::uint64_t nextId = 1000;
    for (ImTextureData* t : ImGui::GetPlatformIO().Textures) {
        if (t->Status == ImTextureStatus_WantCreate) {
            t->SetTexID(ImTextureID{nextId++});
            t->SetStatus(ImTextureStatus_OK);
        } else if (t->Status == ImTextureStatus_WantDestroy && t->UnusedFrames > 0) {
            t->SetTexID(imgui::invalidTextureId);
            t->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

int registeredTextures() { return ImGui::GetPlatformIO().Textures.Size; }

} // namespace

// An image not drawn for the idle time is released, within the budget too: its texture goes through the backend's
// destruction, and it decodes again when next drawn. One drawn on every frame stays however long it is shown.
TEST(ImageCache, ReleasesImagesNotDrawnForTheIdleTime) {
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    ImageCache& cache = h.images();
    EXPECT_EQ(cache.idleSeconds(), ImageCache::defaultIdleSeconds);
    EXPECT_EQ(ImageCache::defaultIdleSeconds, 30.0);
    cache.setIdleSeconds(10);
    const auto frame = [&] {
        EXPECT_TRUE(cache.get("app:/orange_8x8.jpg").ready()); // on screen
        h.renderFrame("nothing");
        backendFrame();
    };
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").ready()); // drawn once, then no longer
    frame();
    frame();
    const int textures = registeredTextures();
    for (int i = 0; i < 4; ++i) {
        h.advanceTime(2.0);
        frame();
    }
    EXPECT_TRUE(cache.contains("app:/rgba_4x2.png")) << "8 s: within its idle time";
    h.advanceTime(2.5);
    frame(); // 10.5 s: released
    EXPECT_FALSE(cache.contains("app:/rgba_4x2.png"));
    EXPECT_TRUE(cache.contains("app:/orange_8x8.jpg")) << "drawn on every frame";
    frame(); // the backend destroys it in this frame; collect() deletes it after the next
    frame();
    EXPECT_EQ(registeredTextures(), textures - 1) << "its texture left ImGui's list";
    h.advanceTime(100.0);
    frame();
    frame();
    EXPECT_TRUE(cache.contains("app:/orange_8x8.jpg")) << "shown: never released";
    EXPECT_EQ(cache.bytes(), 8u * 8u * 4u);

    cache.setIdleSeconds(0); // off: kept within the budget however long
    EXPECT_TRUE(cache.get("app:/rgba_4x2.png").ready());
    h.advanceTime(1000.0);
    frame();
    frame();
    EXPECT_TRUE(cache.contains("app:/rgba_4x2.png"));
    cache.setIdleSeconds(-1);
    EXPECT_EQ(cache.idleSeconds(), 0.0);
    cache.setIdleSeconds(std::numeric_limits<double>::quiet_NaN());
    EXPECT_EQ(cache.idleSeconds(), 0.0);
}

// While the app renders no frames, the engine sleeps until secondsUntilIdleSweep() and calls sweepIdle(): the images
// whose idle time ran out go, in batches (a quarter of the idle time apart at the closest), and the one frame the
// backend needs to destroy their textures is asked for. Images drawn in the last two frames (on screen) never count:
// an idle app showing only those doesn't wake for them.
TEST(ImageCache, SweepsIdleImagesWithoutFrames) {
    test::TempDir dir;
    for (const char* name : {"a.png", "b.png", "c.png"})
        dir.write(name, asText(testFile("rgba_4x2.png")));
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ImageCache& cache = h.images();
    cache.setIdleSeconds(8);
    const auto frame = [&](std::initializer_list<const char*> shown) {
        for (const char* name : shown)
            EXPECT_TRUE(cache.get(name).ready());
        h.renderFrame("nothing");
        backendFrame();
    };
    frame({"app:/a.png"}); // `a` drawn at 0
    EXPECT_EQ(cache.secondsUntilIdleSweep(), std::numeric_limits<double>::infinity()) << "drawn in the last frame";
    h.advanceTime(3.0);
    frame({"app:/b.png"}); // `b` at 3
    h.advanceTime(1.0);
    frame({"app:/c.png"}); // `c` from 4 on: on screen
    frame({"app:/c.png"});
    // Idle from here.
    EXPECT_NEAR(cache.secondsUntilIdleSweep(), 4.0, 0.1) << "`a` runs out at 8";
    h.advanceTime(4.0);
    EXPECT_LE(cache.secondsUntilIdleSweep(), 0.0);
    clearFrameRequests();
    EXPECT_EQ(cache.sweepIdle(), 1u);
    EXPECT_FALSE(cache.contains("app:/a.png"));
    EXPECT_EQ(secondsUntilFrame(), 0.0) << "the frame in which the backend destroys its texture";
    // `b` runs out at 11, but the next sweep waits for a quarter of the idle time after this one (at 10).
    EXPECT_NEAR(cache.secondsUntilIdleSweep(), 3.0, 0.1);
    frame({"app:/c.png"}); // that frame
    frame({"app:/c.png"});
    clearFrameRequests();
    h.advanceTime(3.0);
    EXPECT_EQ(cache.sweepIdle(), 1u);
    EXPECT_FALSE(cache.contains("app:/b.png"));
    EXPECT_TRUE(cache.contains("app:/c.png"));
    EXPECT_EQ(cache.secondsUntilIdleSweep(), std::numeric_limits<double>::infinity()) << "only what's on screen";
    clearFrameRequests();
}

// Evicting gives the memory back: 30 decoded 1920 x 620 images (4.5 MiB each, a game's hero image) released by the
// idle time leave the memory the heaps hold from the OS where it was before them. Without an upload the CPU pixels
// are what the textures hold; uploaded by a (simulated) backend, the pixels go right after the upload, and an evicted
// texture is destroyed by the backend in the frame after the eviction, then deleted (by the budget, by clear()).
//
// The heaps' committed bytes, not the process's private bytes: a test before this one that made a GPU device (the `gl`
// tests: gpu_texture_uploads_test.cpp) leaves 75 to 110 MB of the graphics driver's mappings, which the OS takes back
// about 6 s after the device went, with no thread of the process; the private bytes then fell during this test as often
// as not (269 MB before the images, 229 MB with them). Where the heaps can't tell (Android), the private bytes.
TEST(ImageCache, EvictionGivesTheMemoryBack) {
    const auto heldFromOs = [] { return platform::heapCommittedBytes().or_else(platform::privateBytes); };
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<SamePngMount>(rawPng(1920, 620)));
    ImageCache& cache = h.images();
    cache.setIdleSeconds(5);
    h.renderFrame("nothing");
    const int textures = registeredTextures();
    const auto hero = [](int i) { return std::format("app:/hero{}.png", i); };
    const std::optional<std::size_t> before = heldFromOs();
    for (int i = 0; i < 30; ++i)
        ASSERT_TRUE(cache.get(hero(i)).ready()) << cache.get(hero(i)).error();
    EXPECT_EQ(cache.bytes(), std::size_t{30} * 1920 * 620 * 4);
    const std::optional<std::size_t> loaded = heldFromOs();
    h.renderFrame("nothing");
    h.advanceTime(6.0);
    h.renderFrame("nothing"); // their idle time ran out: released (never uploaded: deleted at once)
    EXPECT_EQ(cache.bytes(), 0u);
    EXPECT_TRUE(cache.names().empty());
    EXPECT_EQ(registeredTextures(), textures);
    const std::optional<std::size_t> after = heldFromOs();
    if (before && loaded && after && !IMLUI_TEST_ASAN && !IMLUI_TEST_HEAP_KEEPS_FREED) {
        EXPECT_GT(*loaded, *before + (std::size_t{100} << 20)) << "the decoded pixels were counted";
        EXPECT_LT(*after, *before + (std::size_t{16} << 20)) << "released: the memory went back";
    }

    // Uploaded by a backend.
    cache.setIdleSeconds(0);
    for (int i = 0; i < 30; ++i)
        ASSERT_TRUE(cache.get(hero(i)).ready());
    h.renderFrame("nothing");
    backendFrame();           // uploaded
    h.renderFrame("nothing"); // collect(): their CPU pixels freed
    int uploaded = 0;
    for (ImTextureData* t : ImGui::GetPlatformIO().Textures)
        if (t->Width == 1920) {
            ++uploaded;
            EXPECT_EQ(t->Status, ImTextureStatus_OK);
            EXPECT_EQ(t->Pixels, nullptr);
        }
    EXPECT_EQ(uploaded, 30);
    const std::optional<std::size_t> onGpu = heldFromOs();
    if (before && onGpu && !IMLUI_TEST_ASAN && !IMLUI_TEST_HEAP_KEEPS_FREED)
        EXPECT_LT(*onGpu, *before + (std::size_t{16} << 20)) << "the pixels live on the GPU only";
    cache.setBudget(std::size_t{3} * 1920 * 620 * 4); // the budget: 27 of them go
    h.renderFrame("nothing");
    EXPECT_EQ(cache.names().size(), 3u);
    h.renderFrame("nothing"); // its NewFrame hands them to the backend
    int destroying = 0;
    for (ImTextureData* t : ImGui::GetPlatformIO().Textures)
        if (t->Status == ImTextureStatus_WantDestroy) ++destroying;
    EXPECT_EQ(destroying, 27) << "handed to the backend for destruction";
    backendFrame();           // destroys them
    h.renderFrame("nothing"); // collect(): deleted
    EXPECT_EQ(registeredTextures(), textures + 3);
    cache.clear();
    for (int i = 0; i < 3; ++i) {
        h.renderFrame("nothing");
        backendFrame();
    }
    h.renderFrame("nothing");
    EXPECT_EQ(registeredTextures(), textures) << "clear() destroys them the same way";
}

// ------------------------------------------------------------------ the Image element

namespace {

class ImageElement : public ::testing::Test {
protected:
    ImageElement() { m_h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR)); }

    /// Runs `code` (which sets `root`) and renders two frames.
    void show(std::string_view code) {
        ASSERT_EQ(m_h.run(code), "");
        m_h.renderFrames("root", 2);
    }
    Image* image(std::string_view name = "img") { return m_h.instance<Image>(name); }

    test::HeadlessFrame m_h{{.builtins = true}};
};

} // namespace

// ApplicationWindow's `imageCacheBudget` sets the cache's budget while the prop exists.
TEST_F(ImageElement, ApplicationWindowSetsTheCacheBudget) {
    show(R"(root = ApplicationWindow { Image { id = "img", source = "rgba_4x2.png" } })");
    EXPECT_EQ(m_h.images().budget(), ImageCache::defaultBudget) << "without the prop";
    show(R"(s = state { budget = 1000 }
            root = ApplicationWindow { imageCacheBudget = bind(s, "budget"),
                                       Image { id = "img2", source = "rgba_4x2.png" } })");
    EXPECT_EQ(m_h.images().budget(), 1000u);
    ASSERT_EQ(m_h.run("s.budget = 0"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(m_h.images().budget(), 0u);
    ASSERT_EQ(m_h.run("s.budget = -5"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(m_h.images().budget(), 0u) << "a negative budget reads as 0";
    EXPECT_TRUE(luaui::errors().empty());
}

// `imageCacheIdleSeconds` sets the cache's idle time while the prop exists.
TEST_F(ImageElement, ApplicationWindowSetsTheCacheIdleTime) {
    show(R"(root = ApplicationWindow { Image { id = "img", source = "rgba_4x2.png" } })");
    EXPECT_EQ(m_h.images().idleSeconds(), ImageCache::defaultIdleSeconds) << "without the prop";
    show(R"(s = state { idle = 5 }
            root = ApplicationWindow { imageCacheIdleSeconds = bind(s, "idle"),
                                       Image { id = "img2", source = "rgba_4x2.png" } })");
    EXPECT_EQ(m_h.images().idleSeconds(), 5.0);
    ASSERT_EQ(m_h.run("s.idle = -1"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(m_h.images().idleSeconds(), 0.0) << "negative: off";
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(ImageElement, DrawsAtItsNaturalSizeTimesTheScale) {
    show(R"(
        s = state { status = nil, calls = 0 }
        root = Column { Image { id = "img", source = "rgba_4x2.png",
                                onStatusChanged = function(self, st) s.status = st; s.calls = s.calls + 1 end } })");
    Image* img = image();
    ASSERT_NE(img, nullptr);
    EXPECT_EQ(img->status(), Image::Status::Ready);
    EXPECT_EQ(img->resolvedSource(), "app:/rgba_4x2.png");
    expectNear(img->lastSize(), {4 * dpiScale(), 2 * dpiScale()});
    EXPECT_EQ(img->implicitWidth(), 4.0);
    EXPECT_EQ(img->implicitHeight(), 2.0);
    EXPECT_EQ(m_h.run(R"(
        assert(s.status == "ready", tostring(s.status))
        assert(s.calls == 1, s.calls)
        assert(img.status == "ready" and img.implicitWidth == 4 and img.implicitHeight == 2))"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(m_h.images().decodeCount(), 1u);
}

TEST_F(ImageElement, ItsReadOnlyPropsAreThereBeforeTheFirstRender) {
    EXPECT_EQ(m_h.run(R"(
        for _, i in ipairs { Image { source = "rgba_4x2.png" }, Image "rgba_4x2.png", Image {} } do
            assert(i.status == "loading" and i.implicitWidth == 0 and i.implicitHeight == 0, tostring(i.status))
        end)"),
              "");
}

// With background decoding (the Engine's setting), the image is "loading" until its decode lands: no error, no
// placeholder, no size; then "ready" at its natural size, with one onStatusChanged.
TEST_F(ImageElement, IsLoadingWhileItDecodesInTheBackground) {
    m_h.images().setAsync(true);
    clearPosted();
    ASSERT_EQ(m_h.run(R"(
        s = state { seen = {} }
        root = Column { Image { id = "img", source = "rgba_4x2.png",
                                onStatusChanged = function(self, st) s.seen[#s.seen + 1] = st end } })"),
              "");
    m_h.renderFrames("root", 1);
    Image* img = image();
    ASSERT_NE(img, nullptr);
    EXPECT_EQ(img->status(), Image::Status::Loading);
    EXPECT_EQ(img->implicitWidth(), 0.0);
    expectNear(img->lastSize(), {0.0f, 0.0f}, "no placeholder while loading");
    EXPECT_TRUE(luaui::errors().empty()) << "loading is not an error";

    ASSERT_TRUE(m_h.images().waitForPending());
    runPosted();
    m_h.renderFrames("root", 2);
    EXPECT_EQ(img->status(), Image::Status::Ready);
    expectNear(img->lastSize(), {4 * dpiScale(), 2 * dpiScale()});
    EXPECT_EQ(m_h.run(R"(assert(#s.seen == 1 and s.seen[1] == "ready", table.concat(s.seen, ",")))"), "");
    EXPECT_TRUE(luaui::errors().empty());
    clearPosted();
}

TEST_F(ImageElement, KeepsTheAspectRatioWhenOneSizeIsSet) {
    show(R"(root = Column {
        Image { id = "wide", source = "rgba_4x2.png", width = 40 },
        Image { id = "tall", source = "app:/rgba_4x2.png", height = 30 },
        Image { id = "both", source = "rgba_4x2.png", width = 10, height = 10, fillMode = "fit" },
    })");
    const float d = dpiScale();
    expectNear(image("wide")->lastSize(), {40 * d, 20 * d});
    expectNear(image("tall")->lastSize(), {60 * d, 30 * d});
    expectNear(image("both")->lastSize(), {10 * d, 10 * d});
    EXPECT_EQ(m_h.images().decodeCount(), 1u) << "one decode per resource name, however many elements";
}

TEST_F(ImageElement, ReportsAMissingFileOnceAndDrawsAPlaceholder) {
    show(R"(root = Column { Image { id = "img", source = "nope.png" }, Image { id = "img2", source = "nope.png" } })");
    Image* img = image();
    EXPECT_EQ(img->status(), Image::Status::Error);
    EXPECT_EQ(img->implicitWidth(), 0.0);
    expectNear(img->lastSize(), {48 * dpiScale(), 48 * dpiScale()}, "the placeholder's size");
    EXPECT_EQ(countErrors("image 'app:/nope.png' not found"), 1u);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(countErrors("image 'app:/nope.png' not found"), 1u);
    EXPECT_EQ(m_h.images().decodeCount(), 1u);
}

// With an onError the script has the message, and the error overlay stays away: a Video's rule, a resource's name too.
TEST_F(ImageElement, TellsOnErrorInsteadOfTheOverlay) {
    show(R"(
        seen = {}
        root = Column { Image { id = "img", source = "nope.png",
                                onError = function(self, message) seen[#seen + 1] = self.status .. ": " .. message end } })");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(m_h.run(R"(assert(#seen == 1 and seen[1] == "error: image 'app:/nope.png' not found", seen[1]))"), "");
    ASSERT_EQ(m_h.run(R"(img.source = "/../bad.png")"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(m_h.run(R"(assert(#seen == 2, #seen))"), "");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// fillMode takes the FillMode names; Lua reads back what it wrote.
TEST_F(ImageElement, TakesTheFillModeNames) {
    show(R"(root = Column { Image { id = "img", source = "rgba_4x2.png", fillMode = "fit" } })");
    EXPECT_EQ(image()->fillMode(), FillMode::Fit);
    const std::pair<std::string_view, FillMode> names[] = {
        {"stretch", FillMode::Stretch}, {"fit", FillMode::Fit}, {"crop", FillMode::Crop}, {"tile", FillMode::Tile}};
    for (const auto& [name, mode] : names) {
        ASSERT_EQ(m_h.run(std::format(R"(img.fillMode = "{0}"; assert(img.fillMode == "{0}"))", name)), "");
        m_h.renderFrames("root", 1);
        EXPECT_EQ(image()->fillMode(), mode) << name;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// An unknown fillMode is reported with the names, and the image keeps its fill mode (here the default, stretch).
TEST_F(ImageElement, ReportsAnUnknownFillModeAndStretches) {
    show(R"(root = Image { id = "img", source = "rgba_4x2.png", fillMode = "cover" })");
    EXPECT_EQ(image()->status(), Image::Status::Ready);
    EXPECT_EQ(image()->fillMode(), FillMode::Stretch);
    EXPECT_TRUE(hasError(R"(Image.fillMode: FillMode ('stretch'|'fit'|'crop'|'tile') expected, got string "cover")"));
}

// status and the onStatusChanged argument are the ImageStatus names, as strings.
TEST_F(ImageElement, StatusReachesLuaAsAString) {
    show(R"(
        seen = {}
        root = Column { Image { id = "img", source = "rgba_4x2.png",
                                onStatusChanged = function(self, st) seen[#seen + 1] = st end } })");
    ASSERT_EQ(m_h.run(R"(img.source = "nope.png")"), "");
    m_h.renderFrames("root", 2);
    ASSERT_EQ(m_h.run(R"(img.source = "")"), "");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(image()->status(), Image::Status::None);
    EXPECT_EQ(m_h.run(R"(
        assert(img.status == "none", tostring(img.status))
        local all = table.concat(seen, ",")
        assert(all == "ready,error,none", all))"),
              "");
}

TEST_F(ImageElement, WithoutSourceTakesNoSpace) {
    show(R"(root = Column { Image { id = "img" } })");
    EXPECT_EQ(image()->status(), Image::Status::None);
    expectNear(image()->lastSize(), {0, 0});
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(ImageElement, FollowsABoundSource) {
    show(R"(
        s = state { src = "rgba_4x2.png" }
        root = Image { id = "img", source = bind(s, "src") })");
    EXPECT_EQ(image()->implicitWidth(), 4.0);
    ASSERT_EQ(m_h.run(R"(s.src = "orange_8x8.jpg")"), "");
    m_h.renderFrames("root", 1);
    EXPECT_EQ(image()->implicitWidth(), 8.0);
    EXPECT_EQ(image()->resolvedSource(), "app:/orange_8x8.jpg");
}

TEST(ImageElementSources, ResolvesRelativeNamesAgainstTheCreatingScript) {
    test::TempDir dir;
    dir.write("pages/page.lua", R"(return Column { Image { id = "img", source = "pic.png" } })");
    dir.write("pages/pic.png", asText(testFile("rgba_4x2.png")));
    test::HeadlessFrame h{{.builtins = true}};
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    ASSERT_EQ(h.run(R"(
        root = ui.__load("app:/pages/page.lua")
        assert(img.__base == "app:/pages/page.lua", img.__base)
        local direct = Image { source = "x.png" }
        assert(direct.__base == "app:/pages/page.lua", "code that isn't a resource uses the main script")
    )"),
              "");
    h.renderFrames("root", 2);
    Image* img = h.instance<Image>("img");
    ASSERT_NE(img, nullptr);
    EXPECT_EQ(img->resolvedSource(), "app:/pages/pic.png");
    EXPECT_EQ(img->status(), Image::Status::Ready);
}

// encodePng (screenshot(), the testing kit's snapshots): an opaque PNG that decodes to the same pixels, alpha dropped.
TEST(ImageEncode, PngRoundTrip) {
    const std::vector<std::uint8_t> rgba = {255, 0, 0, 255, 0, 255, 0, 10,  0, 0, 255, 255,
                                            1,   2, 3, 0,   9, 8,   7, 255, 4, 5, 6,   255};
    const std::vector<std::byte> png = imlui::encodePng(3, 2, rgba);
    ASSERT_FALSE(png.empty());
    const imlui::DecodedImage image = imlui::decodeImage(png);
    ASSERT_TRUE(image.ok()) << image.error;
    ASSERT_EQ(image.width, 3);
    ASSERT_EQ(image.height, 2);
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        EXPECT_EQ(image.rgba[i], rgba[i]);
        EXPECT_EQ(image.rgba[i + 1], rgba[i + 1]);
        EXPECT_EQ(image.rgba[i + 2], rgba[i + 2]);
        EXPECT_EQ(image.rgba[i + 3], 255);
    }
    EXPECT_TRUE(imlui::encodePng(3, 3, rgba).empty()) << "the size doesn't match the pixels";
    EXPECT_TRUE(imlui::encodePng(0, 0, {}).empty());
}
